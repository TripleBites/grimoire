#pragma once
// Conversions between dtypes that need no policy decisions:
//   cast<To>(dense)     dense -> dense (e.g. f32 <-> bf16), always contiguous output
//   dequantize(packed)  packed -> f32, value = q * scale

#include "grimoire/tensor/tensor.hpp"

namespace grim {

template <DenseDType To, DenseDType From>
Tensor<To> cast(const Tensor<From>& src) {
    GRIM_CHECK(src.defined(), "cast of an undefined tensor");
    Tensor<To> out = Tensor<To>::allocate(src.shape());
    const int64_t C = src.cols(), ls = src.last_stride();
    for (int64_t r = 0; r < src.rows(); ++r) {
        const auto* s = src.row_ptr(r);
        auto* d = out.row_ptr(r);
        for (int64_t j = 0; j < C; ++j) d[j] = To::from_float(From::to_float(s[j * ls]));
    }
    return out;
}

template <PackedDType D>
Tensor<f32_t> dequantize(const Tensor<D>& q) {
    GRIM_CHECK(q.defined(), "dequantize of an undefined tensor");
    Tensor<f32_t> out = Tensor<f32_t>::allocate(q.shape());
    const int64_t C = q.cols(), rw = q.row_words();
    for (int64_t r = 0; r < q.rows(); ++r) {
        const uint64_t* row = q.row_ptr(r);
        const float s = q.scale(r);
        float* d = out.row_ptr(r);
        for (int64_t j = 0; j < C; ++j) d[j] = static_cast<float>(D::read(row, rw, j)) * s;
    }
    return out;
}

}  // namespace grim
