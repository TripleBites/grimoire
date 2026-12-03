#pragma once
// Shared helpers for grimoire tests: deterministic random tensors and
// independent (slow, obviously-correct) reference implementations.

#include <cmath>
#include <random>

#include "grimoire/grimoire.hpp"

namespace grim::test {

inline Tensor<f32_t> randn(const Shape& shape, uint32_t seed, float stddev = 1.0f) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, stddev);
    auto t = Tensor<f32_t>::allocate(shape);
    for (int64_t i = 0; i < shape.numel(); ++i) t.data()[i] = dist(rng);
    return t;
}

// Reference A * B^T using only the bounds-checked get() path.
// Works for any dtype pair because get() returns the dequantized float.
template <class DA, class DB>
Tensor<f32_t> ref_matmul_nt(const Tensor<DA>& a, const Tensor<DB>& b) {
    const int64_t M = a.dim(0), N = b.dim(0), K = a.dim(1);
    auto out = Tensor<f32_t>::allocate({M, N});
    for (int64_t i = 0; i < M; ++i)
        for (int64_t j = 0; j < N; ++j) {
            double acc = 0.0;
            for (int64_t k = 0; k < K; ++k)
                acc += static_cast<double>(a.get({i, k})) * static_cast<double>(b.get({j, k}));
            out.set({i, j}, static_cast<float>(acc));
        }
    return out;
}

// Largest |x - y| relative to max(1, |y|).
inline double max_rel_err(const Tensor<f32_t>& x, const Tensor<f32_t>& y) {
    double worst = 0.0;
    for (int64_t i = 0; i < x.dim(0); ++i)
        for (int64_t j = 0; j < x.dim(1); ++j) {
            const double a = x.get({i, j}), b = y.get({i, j});
            worst = std::max(worst, std::fabs(a - b) / std::max(1.0, std::fabs(b)));
        }
    return worst;
}

}  // namespace grim::test
