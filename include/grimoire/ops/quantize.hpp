#pragma once
// f32 -> packed quantization.
//
// Ternary (BitNet b1.58 style "absmean"):
//   s = mean(|x|) over the row (PerRow) or the whole tensor (PerTensor)
//   q = clamp(round(x / s), -1, 1)     i.e. q != 0  <=>  |x| >= s / 2
//   stored scale = s, so dequantized value = q * s
//
// Binary:
//   s = mean(|x|),  q = sign(x) with sign(0) = +1
//
// The *_into versions reuse dst's memory, which is what a training loop wants:
// allocate the packed weights once, then re-quantize from the f32 latent
// weights every forward pass. dst's ScaleMode decides how scales are computed.

#include "grimoire/tensor/tensor.hpp"

namespace grim {

void quantize_into(Tensor<ternary_t>& dst, const Tensor<f32_t>& src);
void quantize_into(Tensor<binary_t>& dst, const Tensor<f32_t>& src);

Tensor<ternary_t> quantize_ternary(const Tensor<f32_t>& src, ScaleMode mode = ScaleMode::PerRow);
Tensor<binary_t> quantize_binary(const Tensor<f32_t>& src, ScaleMode mode = ScaleMode::PerRow);

}  // namespace grim
