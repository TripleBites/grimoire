// Shape, Buffer, dtype traits.

#include <cstdint>

#include "grim_test.hpp"
#include "grimoire/grimoire.hpp"

using namespace grim;

TEST_CASE("shape: basics") {
    Shape s{2, 3, 4};
    CHECK_EQ(s.rank(), 3);
    CHECK_EQ(s.numel(), 24);
    CHECK_EQ(s[0], 2);
    CHECK_EQ(s.last(), 4);
    CHECK_EQ(s.str(), std::string("[2, 3, 4]"));
    CHECK(s == (Shape{2, 3, 4}));
    CHECK(!(s == (Shape{2, 3})));
    CHECK(!(s == (Shape{2, 3, 5})));
}

TEST_CASE("shape: scalar and empty dims") {
    Shape scalar;
    CHECK_EQ(scalar.rank(), 0);
    CHECK_EQ(scalar.numel(), 1);
    CHECK_EQ((Shape{3, 0, 2}).numel(), 0);
}

TEST_CASE("shape: rejects bad input") {
    CHECK_THROWS_AS((Shape{1, 2, 3, 4, 5, 6, 7}), Error);
    CHECK_THROWS_AS((Shape{2, -1}), Error);
    Shape s{2, 3};
    CHECK_THROWS_AS(s[2], Error);
    CHECK_THROWS_AS(s[-1], Error);
}

TEST_CASE("buffer: aligned and zeroed") {
    for (size_t bytes : {size_t{0}, size_t{1}, size_t{63}, size_t{64}, size_t{1000}}) {
        Buffer b(bytes);
        CHECK_EQ(reinterpret_cast<uintptr_t>(b.data()) % Buffer::kAlign, uintptr_t{0});
        CHECK(b.capacity() >= bytes);
        CHECK_EQ(b.capacity() % Buffer::kAlign, size_t{0});
        const auto* p = static_cast<const unsigned char*>(b.data());
        bool all_zero = true;
        for (size_t i = 0; i < b.capacity(); ++i) all_zero = all_zero && p[i] == 0;
        CHECK(all_zero);
    }
}

TEST_CASE("dtype: bf16 round trip and rounding") {
    for (float v : {0.0f, 1.0f, -2.5f, 3.140625f, 65280.0f, -1e-3f}) {
        const float back = bf16::from_float(v).to_float();
        CHECK_NEAR(back, v, std::fabs(v) * (1.0f / 128.0f));  // 8 bits of mantissa
    }
    // Exactly representable values survive unchanged.
    CHECK_EQ(bf16::from_float(1.5f).to_float(), 1.5f);
    // Round-to-nearest-even: 1 + 2^-8 is exactly halfway between 1 and 1 + 2^-7 -> rounds to 1.
    CHECK_EQ(bf16::from_float(1.0f + 1.0f / 256.0f).to_float(), 1.0f);
    CHECK(std::isnan(bf16::from_float(std::nanf("")).to_float()));
}

TEST_CASE("dtype: i8 saturates and rounds") {
    CHECK_EQ(i8_t::from_float(300.0f), int8_t{127});
    CHECK_EQ(i8_t::from_float(-300.0f), int8_t{-128});
    CHECK_EQ(i8_t::from_float(2.6f), int8_t{3});
    CHECK_EQ(i8_t::from_float(std::nanf("")), int8_t{0});
}

TEST_CASE("dtype: names") {
    CHECK_EQ(dtype_name(DType::Ternary), std::string_view("ternary"));
    CHECK_EQ(dtype_name(f32_t::id), std::string_view("f32"));
}

// Compile-time checks: the type system is the API.
static_assert(DenseDType<f32_t> && DenseDType<bf16_t> && DenseDType<i8_t>);
static_assert(PackedDType<ternary_t> && PackedDType<binary_t>);
// Dense-only operations don't exist on packed tensors, and vice versa.
template <class T> concept CanTranspose = requires(T t) { t.transpose(0, 1); };
template <class T> concept HasAt = requires(T t) { t.at({0, 0}); };
template <class T> concept HasScale = requires(T t) { t.scale(0); };
template <class T> concept HasFloatSet = requires(T t) { t.set({0}, 1.0f); };
static_assert(CanTranspose<Tensor<f32_t>> && !CanTranspose<Tensor<ternary_t>>);
static_assert(HasAt<Tensor<bf16_t>> && !HasAt<Tensor<ternary_t>>);
static_assert(HasScale<Tensor<binary_t>> && !HasScale<Tensor<f32_t>>);
static_assert(HasFloatSet<Tensor<i8_t>> && !HasFloatSet<Tensor<binary_t>>);
// Dense tensors pay nothing for the scale slot packed tensors carry.
static_assert(sizeof(Tensor<f32_t>) < sizeof(Tensor<ternary_t>));
