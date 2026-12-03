# grimoire

A small C++20 library for ML experiments. The foundation is `Tensor<D>`: one
tensor template that handles full-precision, ternary, and binary data, with all
math kept outside the class in free functions.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/grimoire_tests            # all tests
./build/grimoire_tests ternary    # tests whose name contains "ternary"
./build/tensor_tour               # sizes + timings demo
```

Options: `-DGRIM_SANITIZE=ON` (ASan + UBSan), `-DGRIM_NATIVE=ON` (`-march=native`),
`-DGRIM_BUILD_TESTS=OFF`, `-DGRIM_BUILD_EXAMPLES=OFF`.

## Layout

```
include/grimoire/
  core/     check.hpp (GRIM_CHECK, grim::Error)  shape.hpp  buffer.hpp
  tensor/   dtype.hpp (traits + concepts)  tensor.hpp  any_tensor.hpp
  ops/      convert.hpp (cast, dequantize)  quantize.hpp  matmul.hpp
  grimoire.hpp   umbrella header
src/ops/    quantize.cpp  matmul.cpp
tests/      grim_test.hpp (tiny harness)  test_*.cpp
examples/   tensor_tour.cpp
```

## The model in five rules

1. **A dtype is a traits struct.** `f32_t`, `bf16_t`, `i8_t` are *dense*;
   `ternary_t`, `binary_t` are *packed*. Concepts `DenseDType` / `PackedDType`
   gate which `Tensor` members and which ops exist, so misuse is a compile error.
2. **Tensor holds data, not math.** Shape (inline, max rank 6), strides, a shared
   64-byte-aligned `Buffer`, and for packed types a float scale per row or per tensor.
3. **Packed = along the last dim.** Each row is `planes` bit-planes of
   `row_words()` 64-bit words. Ternary: `[nonzero mask | sign mask]`. Binary: `[sign mask]`
   (bit 1 = -1). **Padding bits are always zero**: kernels depend on it.
4. **Views share memory.** Dense: `slice`, `transpose`, `reshape`. Packed: `slice`
   on outer dims and `reshape` that keeps the last dim. There's no transpose view
   for packed tensors.
5. **Kernels per dtype pair.** `matmul_nt(out, a, b)` computes `A * B^T` with
   overloads for f32/bf16/i8 (any mix), f32×ternary, f32×binary,
   ternary×ternary, binary×binary. Kernels use `row_ptr()`; `get/set/at` are
   bounds-checked slow paths for tests and tooling.

`AnyTensor` (a `std::variant` of the typed tensors) is for the edges: parameter
lists, serialization, Python bindings.

## Training low-bit layers

Packed tensors never hold gradients. A ternary layer keeps f32 latent weights for
the optimizer and refreshes a packed copy in place each forward pass:

```cpp
auto latent = Tensor<f32_t>::allocate({out, in});
auto packed = Tensor<ternary_t>::allocate(latent.shape());
// each step:
quantize_into(packed, latent);   // absmean ternary, no allocation
matmul_nt(y, x, packed);         // forward
// backward: straight-through estimator -> gradient on `latent`
```

## Adding a dtype

Add a traits struct in `dtype.hpp` that satisfies `DenseDType` or `PackedDType`,
add it to `TensorVariant` in `any_tensor.hpp`, and add whichever kernels it needs.
Test each new kernel against `ref_matmul_nt` in `tests/test_util.hpp`.
