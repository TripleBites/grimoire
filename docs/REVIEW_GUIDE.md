# grimoire: Code Review Guide

A walkthrough of the tensor foundation: what each file does, how the pieces
fit together, and why things are built the way they are. Read it top to bottom
with the code open beside it.

---

## 1. The big picture

```mermaid
flowchart TB
    subgraph core["core/ — no ML knowledge"]
        check["check.hpp<br/>GRIM_CHECK, grim::Error"]
        shape["shape.hpp<br/>Shape, Strides"]
        buffer["buffer.hpp<br/>aligned, zeroed memory"]
    end

    subgraph tensor["tensor/ — data, no math"]
        dtype["dtype.hpp<br/>dtype traits + concepts"]
        tens["tensor.hpp<br/>Tensor&lt;D&gt;"]
        any["any_tensor.hpp<br/>AnyTensor (runtime type)"]
    end

    subgraph ops["ops/ — all the math"]
        convert["convert.hpp<br/>cast, dequantize"]
        quant["quantize.hpp/.cpp<br/>f32 → ternary/binary"]
        mm["matmul.hpp/.cpp<br/>kernels per dtype pair"]
    end

    check --> shape --> tens
    buffer --> tens
    dtype --> tens
    tens --> any
    tens --> convert
    tens --> quant
    tens --> mm
```

**The one rule everything follows:** `Tensor` stores data. Free functions in
`ops/` do math. Arrows only point down, so `Tensor` never knows an op exists.

### Suggested reading order

| # | File | Time | Focus on |
|---|------|------|----------|
| 1 | `core/check.hpp`, `shape.hpp`, `buffer.hpp` | 5 min | Small building blocks |
| 2 | `tensor/dtype.hpp` | 10 min | **The key idea.** Traits and concepts |
| 3 | `tensor/tensor.hpp` | 25 min | Biggest file. Read it alongside section 4 below |
| 4 | `ops/convert.hpp`, `ops/quantize.*` | 10 min | Your first look at kernels using `row_ptr()` |
| 5 | `ops/matmul.*` | 15 min | Bit tricks |
| 6 | `tensor/any_tensor.hpp` | 5 min | The runtime edge |
| 7 | `tests/`, `examples/tensor_tour.cpp` | as needed | How it's meant to be used |

---

## 2. `core/`: the plumbing

| File | What it is | Design decision |
|------|-----------|-----------------|
| `check.hpp` | `GRIM_CHECK(cond, msg)` throws `grim::Error` with file:line | Errors are exceptions, not asserts, because this is an experimentation library and loud failures beat silent UB. The message is only built when the check fails, so it costs nothing on success. |
| `shape.hpp` | `Shape` holds up to 6 dims **inline** (`std::array`, no heap). `Strides` uses the same storage. | Copying a tensor or making a view never allocates. Rank 6 covers batch × heads × seq × dim, plus room to spare. |
| `buffer.hpp` | One allocation, **64-byte aligned**, **zero-filled** | 64 bytes is a cache line and fits AVX-512 loads. Zero-filling is what guarantees the packed padding bits start at zero. |

```
Buffer (shared_ptr, refcounted)
┌──────────────────────────────────────────┬───────────┐
│ bytes you asked for                      │ zero pad  │ ← rounded up to 64
└──────────────────────────────────────────┴───────────┘
 ▲ 64-byte aligned
```

---

## 3. `dtype.hpp`: the key idea

A **dtype is a small struct of facts**, not a value type. `Tensor<D>` asks `D`
how to store things.

```mermaid
flowchart LR
    subgraph Dense["DenseDType"]
        f32["f32_t<br/>storage = float"]
        bf["bf16_t<br/>storage = bf16"]
        i8["i8_t<br/>storage = int8_t"]
    end
    subgraph Packed["PackedDType"]
        t["ternary_t<br/>2 planes × uint64"]
        b["binary_t<br/>1 plane × uint64"]
    end
```

| Dense traits provide | Packed traits provide |
|---|---|
| `storage` | `storage` (always `uint64_t`) |
| `to_float(s)`, `from_float(f)` | `planes`, `lanes` (64) |
| | `valid_q(q)`, `read(row, rw, j)`, `write(row, rw, j, q)` |

The **concepts** `DenseDType` and `PackedDType` gate the API. In `tensor.hpp`
you'll see `requires DenseDType<D>` on members like `transpose()` and `at()`.
That turns misuse into a compile error:

```cpp
Tensor<ternary_t> w = ...;
w.transpose(0, 1);   // ❌ won't compile: no transpose view for packed data
w.at({0, 0});        // ❌ won't compile: you can't take a reference to 2 bits
w.get_q({0, 0});     // ✅ returns -1 / 0 / +1
```

`test_core.cpp` has `static_assert`s that lock this behaviour in.

**To review:** the bit layout lives *only* in `ternary_t::read/write` and
`binary_t::read/write`. If you ever change the format, that's the place to start.
The kernels in `matmul.cpp` also know the layout, for speed.

---

## 4. `tensor.hpp`: `Tensor<D>`

### What a tensor holds

```
Tensor<D>
├── shape_     Shape            [2, 3, 4]
├── strides_   Strides          how far to step per dim (in storage units)
├── buf_       shared_ptr<Buffer>  ← views share this
├── data_      storage*         start of THIS view (may be inside buf_)
└── scales_    Scales | (nothing)   ← packed only; zero bytes for dense
                                      thanks to [[no_unique_address]]
```

### Rows and columns: the vocabulary every kernel uses

Any tensor is treated as **rows × cols**, where *cols = last dim* and
*rows = everything else flattened*:

```
shape [2, 3, 4]   →   rows() = 2·3 = 6,   cols() = 4

 row 0  [ . . . . ]   ← (0,0,:)
 row 1  [ . . . . ]   ← (0,1,:)
 row 2  [ . . . . ]   ← (0,2,:)
 row 3  [ . . . . ]   ← (1,0,:)
 ...
```

`row_ptr(r)` turns a flat row number into a pointer, even for strided views.
**Kernels only ever use `row_ptr()`.** `get/set/at` are bounds-checked slow
paths meant for tests and tooling.

### Dense memory: ordinary strides

```
Tensor<f32_t> {2, 3}         strides = {3, 1}
memory:  [ a b c | d e f ]

.transpose(0,1) → shape {3, 2}, strides = {1, 3}   (same memory, no copy)
.slice(1, 1, 3) → shape {2, 2}, data_ += 1         (same memory, no copy)
.contiguous()   → copies only if needed
```

### Packed memory: bit-planes per row

Example: `Tensor<ternary_t>` with shape `{3, 130}`:

```
row_words = ceil(130 / 64) = 3      stride(0) = planes · row_words = 6 words

            ┌──── nz plane (3 words) ────┐┌─── sign plane (3 words) ───┐
row 0:      [ w0      w1      w2·······  ][ w0      w1      w2·······  ]
row 1:      [ ...                        ][ ...                        ]
row 2:      [ ...                        ][ ...                        ]
                              └──┬──┘
                    bits 130..191 = padding, ALWAYS 0

value at bit j:   nz=0        →  0
                  nz=1, s=0   → +1
                  nz=1, s=1   → -1

scales_:  [ s0  s1  s2 ]  (PerRow)     or    [ s ]  (PerTensor, strides all 0)
get({r, j}) = q · scale(r)
```

Binary is the same with a single sign plane: bit 1 = −1, bit 0 = +1. A freshly
allocated binary tensor is therefore all +1.

### Design decisions to check

| Decision | Why |
|---|---|
| Pack along the **last** dim only | Dot products run along K. A weight matrix stored `[out, in]` puts K inside each row, which is exactly what the kernels stream through. |
| Padding bits **always zero** | Popcount and bit-scan kernels need no edge handling. `quantize_into` writes whole words to keep this true. |
| Packed views: **outer-dim slices only** | Slicing inside a 64-bit word would need bit offsets everywhere. Not worth it. |
| PerTensor = PerRow with **zero strides** | One code path. `scale(r)` always works, and per-tensor just points every row at the same float. |
| `slice` also moves the **scale pointer** | So `w.slice(0, 4, 8)` is a valid weight matrix with the right scales. |

---

## 5. `ops/`: the math

### `convert.hpp`
- `cast<To>(dense)` converts f32 ↔ bf16 ↔ i8. The output is always contiguous.
- `dequantize(packed)` returns f32 with `q · scale`. This is the
  "unpack and compare" path the tests use.

### `quantize.hpp/.cpp`

```
f32 row:   [ 0.0  0.1  -1.0  2.0  0.9  -2.0 ]
s = mean|x| = 1.0          threshold = s/2 = 0.5

ternary q: [  0    0    -1   +1   +1    -1  ]   scale = 1.0
binary  q: [ +1   +1    -1   +1   +1    -1  ]   scale = 1.0
```

`quantize_into(dst, src)` **reuses dst's memory**. This is the training pattern:

```mermaid
sequenceDiagram
    participant Opt as Optimizer
    participant L as latent: Tensor<f32_t>
    participant P as packed: Tensor<ternary_t>
    participant K as matmul_nt
    loop every step
        L->>P: quantize_into(packed, latent)  (no allocation)
        P->>K: forward: y = x · packedᵀ
        K-->>L: backward (STE): grad goes to latent
        Opt->>L: update f32 weights
    end
```

Packed tensors **never hold gradients**, which keeps the tensor class simple.

### `matmul.hpp/.cpp`

There are two operations:
- `matmul_nt(out, a, b)` → `out = A · Bᵀ`. This is the linear-layer shape and
  works for every dtype pair.
- `matmul(out, a, b)` → `out = A · B`, dense only.

**Overload resolution is the dispatcher.** There's no runtime switch:

```mermaid
flowchart LR
    call["matmul_nt(out, a, b)"] --> q{types of a, b?}
    q -->|dense × dense| T["template&lt;DenseDType, DenseDType&gt;<br/>header; any strides; f32 accumulate"]
    q -->|f32 × ternary| A["add / subtract only<br/>walk set bits"]
    q -->|f32 × binary| B["sum(x) − 2·sum(x where −1)"]
    q -->|ternary × ternary| C["popcount(nz&nz) − 2·popcount(sign xor)"]
    q -->|binary × binary| D["K − 2·popcount(a xor b)"]
    q -->|anything else| E["❌ compile error"]
```

The core of ternary × ternary, one 64-element word at a time:

```
both = a_nz & b_nz               ← positions where both are non-zero
neg  = both & (a_sg ^ b_sg)      ← ...and the signs differ  (product = −1)
dot += popcount(both) − 2·popcount(neg)
```

**To review:**
- These are **reference** kernels: scalar and readable. Faster SIMD versions
  should keep the same signatures and be tested against these.
- The packed kernels require `x` to be contiguous along K and throw otherwise
  (`require_unit_last_stride`). The dense template accepts any strides.
- Every kernel **overwrites** `out`; none of them accumulate into it.
- The two-argument versions (`matmul_nt(a, b)`) allocate and return the result.

---

## 6. `any_tensor.hpp`: the runtime edge

```
            compile time                │          runtime
                                        │
 Tensor<f32_t>  Tensor<ternary_t> ...   │   AnyTensor = std::variant<...>
   (kernels, zero overhead)        ─────┼──▶ (param lists, save/load, Python)
                                        │
          ◀──── .as<ternary_t>() / .visit([](auto& t){...}) ────
```

**Why have both?** Templates are fast but can't sit in a
`std::vector<Param>` holding mixed types, and they can't cross into Python.
`AnyTensor` is a plain `std::variant`, so adding a dtype means adding one line
to `TensorVariant`.

---

## 7. Tests at a glance

| File | Covers |
|---|---|
| `grim_test.hpp` | Tiny harness: `TEST_CASE`, `CHECK*`, `REQUIRE*`, plus a name filter from the command line |
| `test_util.hpp` | `randn()`, plus `ref_matmul_nt()`, a slow reference built **only on `get()`** so it's independent of the kernels |
| `test_core.cpp` | Shape, Buffer, bf16 rounding, compile-time API checks |
| `test_tensor_dense.cpp` | Views, contiguity, clone, cast |
| `test_tensor_packed.cpp` | Word-boundary bits (63/64/65/127/128/129), **padding stays zero**, scale slicing |
| `test_quantize.cpp` | Formula checks, hand-worked values, `quantize_into` reusing memory, 16×/32× size |
| `test_matmul.cpp` | Every kernel × K ∈ {1, 7, 63, 64, 65, 128, 200} against the reference |
| `test_any_tensor.cpp` | Mixed-dtype lists, `visit`, wrong-type `as<>` |

```sh
./build/grimoire_tests packed     # run just the packed-tensor tests
```

---

## 8. Known limits (on purpose, for now)

- Kernels are scalar and single-threaded. SIMD and threads come next, behind the same API.
- `matmul` is rank-2 only. Batched or broadcast versions can flatten leading dims using `rows()`.
- No f16, autograd, or arena allocator yet. Each would be its own file in `ops/` or `core/`.
- `Tensor` isn't thread-safe for concurrent writes. Views share memory by design.
- Element access uses `initializer_list` (`t.get({i, j})`), which suits tests. Bulk access should go through `row_ptr()`.

## 9. Questions worth asking yourself while reviewing

1. Does the `[nz | sign]` per-row layout suit the SIMD kernels you want to write,
   or would interleaving the words (`nz0, s0, nz1, s1…`) be better?
2. Should per-group scales (e.g., one per 128 columns) be a third `ScaleMode`?
3. Is exceptions-on-error the behaviour you want long term, or should
   kernels be `noexcept` with checks only in debug builds?
4. Do you want `Tensor` to stay move-and-copy-cheap (shared buffers), or should
   ownership be explicit (unique buffer + `view()`)?
