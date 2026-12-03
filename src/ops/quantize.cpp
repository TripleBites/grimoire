#include "grimoire/ops/quantize.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace grim {
namespace {

double row_abs_sum(const float* x, int64_t C, int64_t ls) {
    double acc = 0.0;
    for (int64_t j = 0; j < C; ++j) acc += std::fabs(x[j * ls]);
    return acc;
}

// One scale per row of src (PerTensor -> the same value repeated).
std::vector<float> absmean_scales(const Tensor<f32_t>& src, ScaleMode mode) {
    const int64_t R = src.rows(), C = src.cols(), ls = src.last_stride();
    std::vector<float> s(static_cast<size_t>(R), 0.0f);
    if (C == 0) return s;
    if (mode == ScaleMode::PerRow) {
        for (int64_t r = 0; r < R; ++r)
            s[static_cast<size_t>(r)] =
                static_cast<float>(row_abs_sum(src.row_ptr(r), C, ls) / static_cast<double>(C));
    } else {
        double total = 0.0;
        for (int64_t r = 0; r < R; ++r) total += row_abs_sum(src.row_ptr(r), C, ls);
        const float m = static_cast<float>(total / static_cast<double>(R * C));
        std::fill(s.begin(), s.end(), m);
    }
    return s;
}

template <class Dst>
void check_dst(const Tensor<Dst>& dst, const Tensor<f32_t>& src) {
    GRIM_CHECK(src.defined() && dst.defined(), "quantize_into needs defined tensors");
    GRIM_CHECK(dst.shape() == src.shape(),
               "quantize_into shape mismatch: dst " + dst.shape().str() + " vs src " + src.shape().str());
}

}  // namespace

void quantize_into(Tensor<ternary_t>& dst, const Tensor<f32_t>& src) {
    check_dst(dst, src);
    const int64_t R = src.rows(), C = src.cols(), ls = src.last_stride(), W = dst.row_words();
    const std::vector<float> scales = absmean_scales(src, dst.scale_mode());

    for (int64_t r = 0; r < R; ++r) {
        const float* x = src.row_ptr(r);
        const float s = scales[static_cast<size_t>(r)];
        const float thr = 0.5f * s;
        uint64_t* nz = dst.row_ptr(r);
        uint64_t* sg = nz + W;
        for (int64_t w = 0; w < W; ++w) {
            uint64_t n = 0, g = 0;
            const int64_t j0 = w * 64, j1 = std::min(C, j0 + 64);
            if (s > 0.0f) {
                for (int64_t j = j0; j < j1; ++j) {
                    const float v = x[j * ls];
                    const uint64_t bit = uint64_t{1} << (j - j0);
                    if (std::fabs(v) >= thr) {
                        n |= bit;
                        if (v < 0.0f) g |= bit;
                    }
                }
            }
            nz[w] = n;  // whole-word writes: padding bits end up zero
            sg[w] = g;
        }
        dst.set_scale(r, s);
    }
}

void quantize_into(Tensor<binary_t>& dst, const Tensor<f32_t>& src) {
    check_dst(dst, src);
    const int64_t R = src.rows(), C = src.cols(), ls = src.last_stride(), W = dst.row_words();
    const std::vector<float> scales = absmean_scales(src, dst.scale_mode());

    for (int64_t r = 0; r < R; ++r) {
        const float* x = src.row_ptr(r);
        uint64_t* bits = dst.row_ptr(r);
        for (int64_t w = 0; w < W; ++w) {
            uint64_t b = 0;
            const int64_t j0 = w * 64, j1 = std::min(C, j0 + 64);
            for (int64_t j = j0; j < j1; ++j)
                if (x[j * ls] < 0.0f) b |= uint64_t{1} << (j - j0);
            bits[w] = b;
        }
        dst.set_scale(r, scales[static_cast<size_t>(r)]);
    }
}

Tensor<ternary_t> quantize_ternary(const Tensor<f32_t>& src, ScaleMode mode) {
    GRIM_CHECK(src.defined() && src.rank() >= 1, "quantize_ternary needs a defined tensor of rank >= 1");
    auto dst = Tensor<ternary_t>::allocate(src.shape(), mode);
    quantize_into(dst, src);
    return dst;
}

Tensor<binary_t> quantize_binary(const Tensor<f32_t>& src, ScaleMode mode) {
    GRIM_CHECK(src.defined() && src.rank() >= 1, "quantize_binary needs a defined tensor of rank >= 1");
    auto dst = Tensor<binary_t>::allocate(src.shape(), mode);
    quantize_into(dst, src);
    return dst;
}

}  // namespace grim
