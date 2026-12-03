#pragma once
// Matrix multiply kernels, one per dtype combination. Missing combinations are
// compile errors, not silent slow paths.
//
//   matmul_nt(out, a, b):  out[i, j] = sum_k a[i, k] * b[j, k]      (A * B^T)
//       a: [M, K], b: [N, K], out: [M, N] f32
//       This is the "linear layer" shape: a = activations, b = weights stored
//       [out_features, in_features]. Both operands are read along K, which is
//       the packed dim, so it is the natural op for ternary/binary tensors.
//
//   matmul(out, a, b):     out[i, j] = sum_k a[i, k] * b[k, j]      (A * B)
//       dense only.
//
// Every kernel overwrites `out` (no accumulate). Two-argument versions
// allocate and return the result.
//
// These are reference kernels: correct, cache-reasonable, scalar. SIMD/threaded
// versions should keep these exact signatures and be tested against them.

#include "grimoire/tensor/tensor.hpp"

namespace grim {

namespace detail {
void check_matmul_nt(const Shape& out, const Shape& a, const Shape& b);
void check_matmul(const Shape& out, const Shape& a, const Shape& b);
}  // namespace detail

// ---------------------------------------------------------------- dense x dense
// Any dense dtypes (f32, bf16, i8, mixed). Accumulates in f32. Handles any strides.
template <DenseDType DA, DenseDType DB>
void matmul_nt(Tensor<f32_t>& out, const Tensor<DA>& a, const Tensor<DB>& b) {
    detail::check_matmul_nt(out.shape(), a.shape(), b.shape());
    const int64_t M = a.dim(0), N = b.dim(0), K = a.dim(1);
    const int64_t a0 = a.stride(0), a1 = a.stride(1);
    const int64_t b0 = b.stride(0), b1 = b.stride(1);
    const int64_t o0 = out.stride(0), o1 = out.stride(1);
    const auto* A = a.data();
    const auto* B = b.data();
    float* O = out.data();
    for (int64_t i = 0; i < M; ++i) {
        for (int64_t j = 0; j < N; ++j) {
            const auto* ar = A + i * a0;
            const auto* br = B + j * b0;
            float acc = 0.0f;
            if (a1 == 1 && b1 == 1) {
                for (int64_t k = 0; k < K; ++k) acc += DA::to_float(ar[k]) * DB::to_float(br[k]);
            } else {
                for (int64_t k = 0; k < K; ++k)
                    acc += DA::to_float(ar[k * a1]) * DB::to_float(br[k * b1]);
            }
            O[i * o0 + j * o1] = acc;
        }
    }
}

template <DenseDType DA, DenseDType DB>
void matmul(Tensor<f32_t>& out, const Tensor<DA>& a, const Tensor<DB>& b) {
    detail::check_matmul(out.shape(), a.shape(), b.shape());
    const int64_t M = a.dim(0), K = a.dim(1), N = b.dim(1);
    const int64_t a0 = a.stride(0), a1 = a.stride(1);
    const int64_t b0 = b.stride(0), b1 = b.stride(1);
    const int64_t o0 = out.stride(0), o1 = out.stride(1);
    const auto* A = a.data();
    const auto* B = b.data();
    float* O = out.data();
    for (int64_t i = 0; i < M; ++i) {
        for (int64_t j = 0; j < N; ++j) O[i * o0 + j * o1] = 0.0f;
        // i-k-j order: streams rows of B and out when they are row-major.
        for (int64_t k = 0; k < K; ++k) {
            const float av = DA::to_float(A[i * a0 + k * a1]);
            for (int64_t j = 0; j < N; ++j) O[i * o0 + j * o1] += av * DB::to_float(B[k * b0 + j * b1]);
        }
    }
}

// ---------------------------------------------------------------- packed kernels
// f32 activations x ternary weights: no multiplies in the inner loop, only add/sub.
void matmul_nt(Tensor<f32_t>& out, const Tensor<f32_t>& x, const Tensor<ternary_t>& w);
// f32 activations x binary weights: dot = sum(x) - 2 * sum(x where w = -1).
void matmul_nt(Tensor<f32_t>& out, const Tensor<f32_t>& x, const Tensor<binary_t>& w);
// ternary x ternary: popcount on (nz & nz) and sign xor.
void matmul_nt(Tensor<f32_t>& out, const Tensor<ternary_t>& a, const Tensor<ternary_t>& b);
// binary x binary: dot = K - 2 * popcount(a xor b)  (XNOR-net).
void matmul_nt(Tensor<f32_t>& out, const Tensor<binary_t>& a, const Tensor<binary_t>& b);

// ---------------------------------------------------------------- allocating wrappers
template <DTypeTraits DA, DTypeTraits DB>
Tensor<f32_t> matmul_nt(const Tensor<DA>& a, const Tensor<DB>& b) {
    GRIM_CHECK(a.rank() == 2 && b.rank() == 2, "matmul_nt needs rank-2 operands");
    auto out = Tensor<f32_t>::allocate({a.dim(0), b.dim(0)});
    matmul_nt(out, a, b);
    return out;
}

template <DenseDType DA, DenseDType DB>
Tensor<f32_t> matmul(const Tensor<DA>& a, const Tensor<DB>& b) {
    GRIM_CHECK(a.rank() == 2 && b.rank() == 2, "matmul needs rank-2 operands");
    auto out = Tensor<f32_t>::allocate({a.dim(0), b.dim(1)});
    matmul(out, a, b);
    return out;
}

}  // namespace grim
