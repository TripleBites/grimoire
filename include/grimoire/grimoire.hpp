#pragma once

#include <cinttypes>

namespace Tensor
{
    enum class DType : uint8_t
    {
        F32,
        F16,
        BF16,
        I8,
        Ternary,
        Binary
    };

    struct f32_t
    {
        using storage = float;
        static constexpr DType id = DType::F32;
        static constexpr bool packed = false;
    };

    struct bf16_t
    {
        using storage = uint16_t; // stored as bf16, computed as f32
        static constexpr DType id = DType::BF16;
        static constexpr bool packed = false;
    };

    struct ternary_t
    {
        using storage = uint64_t;
        static constexpr DType id = DType::Ternary;
        static constexpr bool packed = true;
        static constexpr int planes = 2; // nonzero mask + sign mask
        static constexpr int lanes = 64; // elements per word
    };

    struct binary_t
    {
        using storage = uint64_t;
        static constexpr DType id = DType::Binary;
        static constexpr bool packed = true;
        static constexpr int planes = 1; // sign mask only
        static constexpr int lanes = 64;
    };

    template <class D>
    concept PackedDType = D::packed;

}
