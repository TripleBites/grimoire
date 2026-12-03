#pragma once
// DType traits. Each dtype is a tiny struct that tells Tensor<D> how its
// elements are stored. Tensor never does math; it only uses these traits to
// read/write single elements on the slow path. Kernels use raw rows.
//
// Dense dtypes:  one storage value per element, strided, viewable any way.
//   storage, to_float(), from_float()
// Packed dtypes: sub-byte elements packed along the LAST dim into 64-bit words,
//   organised as `planes` bit-planes per row:  row = [plane0 words | plane1 words | ...]
//   storage, planes, lanes, valid_q(), read(), write()

#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <string_view>

namespace grim {

enum class DType : uint8_t { F32, BF16, I8, Ternary, Binary };

constexpr std::string_view dtype_name(DType d) {
    switch (d) {
        case DType::F32: return "f32";
        case DType::BF16: return "bf16";
        case DType::I8: return "i8";
        case DType::Ternary: return "ternary";
        case DType::Binary: return "binary";
    }
    return "?";
}

// ---------------------------------------------------------------- bf16 value
struct bf16 {
    uint16_t bits = 0;

    // Round-to-nearest-even, NaN stays NaN.
    static bf16 from_float(float f) {
        const uint32_t u = std::bit_cast<uint32_t>(f);
        if ((u & 0x7fffffffu) > 0x7f800000u) return bf16{static_cast<uint16_t>((u >> 16) | 0x40u)};
        const uint32_t rounding = 0x7fffu + ((u >> 16) & 1u);
        return bf16{static_cast<uint16_t>((u + rounding) >> 16)};
    }
    float to_float() const { return std::bit_cast<float>(static_cast<uint32_t>(bits) << 16); }
};
static_assert(sizeof(bf16) == 2);

// ---------------------------------------------------------------- dense dtypes
struct f32_t {
    using storage = float;
    static constexpr DType id = DType::F32;
    static constexpr bool packed = false;
    static float to_float(storage v) { return v; }
    static storage from_float(float v) { return v; }
};

struct bf16_t {
    using storage = bf16;
    static constexpr DType id = DType::BF16;
    static constexpr bool packed = false;
    static float to_float(storage v) { return v.to_float(); }
    static storage from_float(float v) { return bf16::from_float(v); }
};

struct i8_t {
    using storage = int8_t;
    static constexpr DType id = DType::I8;
    static constexpr bool packed = false;
    static float to_float(storage v) { return static_cast<float>(v); }
    static storage from_float(float v) {
        if (std::isnan(v)) return 0;
        return static_cast<int8_t>(std::clamp(std::nearbyint(v), -128.0f, 127.0f));
    }
};

// ---------------------------------------------------------------- packed dtypes
// Ternary {-1, 0, +1}: two bit-planes per row.
//   plane 0 (nz):   bit = 1 if the value is non-zero
//   plane 1 (sign): bit = 1 if the value is negative (only meaningful where nz = 1)
struct ternary_t {
    using storage = uint64_t;
    static constexpr DType id = DType::Ternary;
    static constexpr bool packed = true;
    static constexpr int planes = 2;
    static constexpr int lanes = 64;

    static constexpr bool valid_q(int q) { return q >= -1 && q <= 1; }

    static int8_t read(const storage* row, int64_t row_words, int64_t j) {
        const int64_t w = j >> 6;
        const storage m = storage{1} << (j & 63);
        if (!(row[w] & m)) return 0;
        return (row[row_words + w] & m) ? int8_t{-1} : int8_t{1};
    }
    static void write(storage* row, int64_t row_words, int64_t j, int q) {
        const int64_t w = j >> 6;
        const storage m = storage{1} << (j & 63);
        row[w] &= ~m;
        row[row_words + w] &= ~m;
        if (q != 0) {
            row[w] |= m;
            if (q < 0) row[row_words + w] |= m;
        }
    }
};

// Binary {-1, +1}: one bit-plane per row. bit = 1 means -1, bit = 0 means +1.
// (So a freshly zeroed binary tensor is all +1.)
struct binary_t {
    using storage = uint64_t;
    static constexpr DType id = DType::Binary;
    static constexpr bool packed = true;
    static constexpr int planes = 1;
    static constexpr int lanes = 64;

    static constexpr bool valid_q(int q) { return q == -1 || q == 1; }

    static int8_t read(const storage* row, int64_t /*row_words*/, int64_t j) {
        return (row[j >> 6] >> (j & 63)) & 1u ? int8_t{-1} : int8_t{1};
    }
    static void write(storage* row, int64_t /*row_words*/, int64_t j, int q) {
        const storage m = storage{1} << (j & 63);
        if (q < 0) row[j >> 6] |= m;
        else row[j >> 6] &= ~m;
    }
};

// ---------------------------------------------------------------- concepts
template <class D>
concept DTypeTraits = requires {
    typename D::storage;
    { D::id } -> std::convertible_to<DType>;
    { D::packed } -> std::convertible_to<bool>;
};

template <class D>
concept DenseDType = DTypeTraits<D> && (!D::packed) &&
    requires(typename D::storage s, float f) {
        { D::to_float(s) } -> std::same_as<float>;
        { D::from_float(f) } -> std::same_as<typename D::storage>;
    };

template <class D>
concept PackedDType = DTypeTraits<D> && D::packed &&
    std::same_as<typename D::storage, uint64_t> && (D::lanes == 64) &&
    requires(typename D::storage* row, const typename D::storage* crow, int64_t n, int q) {
        { D::planes } -> std::convertible_to<int>;
        { D::valid_q(q) } -> std::same_as<bool>;
        { D::read(crow, n, n) } -> std::same_as<int8_t>;
        D::write(row, n, n, q);
    };

static_assert(DenseDType<f32_t> && DenseDType<bf16_t> && DenseDType<i8_t>);
static_assert(PackedDType<ternary_t> && PackedDType<binary_t>);
static_assert(!DenseDType<ternary_t> && !PackedDType<f32_t>);

}  // namespace grim
