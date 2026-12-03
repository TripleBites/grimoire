// f32 -> ternary/binary quantization and dequantization.

#include <cmath>

#include "grim_test.hpp"
#include "test_util.hpp"

using namespace grim;
using grim::test::randn;

namespace {

int expected_ternary(float x, float s) {
    if (s <= 0.0f) return 0;
    return static_cast<int>(std::clamp(std::round(x / s), -1.0f, 1.0f));
}

}  // namespace

TEST_CASE("quantize: ternary absmean per row matches the formula") {
    auto w = randn({5, 130}, 1);
    auto q = quantize_ternary(w);
    REQUIRE_EQ(q.shape(), w.shape());
    for (int64_t r = 0; r < 5; ++r) {
        double sum = 0;
        for (int64_t j = 0; j < 130; ++j) sum += std::fabs(w.get({r, j}));
        const float s = static_cast<float>(sum / 130.0);
        CHECK_NEAR(q.scale(r), s, 1e-6);
        int mismatches = 0;
        for (int64_t j = 0; j < 130; ++j)
            mismatches += q.get_q({r, j}) != expected_ternary(w.get({r, j}), s);
        CHECK_EQ(mismatches, 0);
    }
}

TEST_CASE("quantize: ternary hand-checked values") {
    // mean|x| = (0 + 0.1 + 1 + 2 + 0.9 + 2) / 6 = 1.0  -> threshold 0.5
    auto w = Tensor<f32_t>::from_values({1, 6}, {0.0f, 0.1f, -1.0f, 2.0f, 0.9f, -2.0f});
    auto q = quantize_ternary(w);
    CHECK_NEAR(q.scale(0), 1.0f, 1e-6);
    CHECK_EQ(q.get_q({0, 0}), int8_t{0});
    CHECK_EQ(q.get_q({0, 1}), int8_t{0});
    CHECK_EQ(q.get_q({0, 2}), int8_t{-1});
    CHECK_EQ(q.get_q({0, 3}), int8_t{1});
    CHECK_EQ(q.get_q({0, 4}), int8_t{1});
    CHECK_EQ(q.get_q({0, 5}), int8_t{-1});
}

TEST_CASE("quantize: all-zero row stays zero") {
    auto w = Tensor<f32_t>::allocate({2, 10});
    w.set({1, 3}, 5.0f);
    auto q = quantize_ternary(w);
    CHECK_EQ(q.scale(0), 0.0f);
    for (int64_t j = 0; j < 10; ++j) CHECK_EQ(q.get_q({0, j}), int8_t{0});
    CHECK_EQ(q.get_q({1, 3}), int8_t{1});
}

TEST_CASE("quantize: ternary per-tensor uses one scale") {
    auto w = randn({4, 33}, 2);
    auto q = quantize_ternary(w, ScaleMode::PerTensor);
    double sum = 0;
    for (int64_t r = 0; r < 4; ++r)
        for (int64_t j = 0; j < 33; ++j) sum += std::fabs(w.get({r, j}));
    const float s = static_cast<float>(sum / (4 * 33));
    for (int64_t r = 0; r < 4; ++r) CHECK_NEAR(q.scale(r), s, 1e-6);
    int mismatches = 0;
    for (int64_t r = 0; r < 4; ++r)
        for (int64_t j = 0; j < 33; ++j) mismatches += q.get_q({r, j}) != expected_ternary(w.get({r, j}), s);
    CHECK_EQ(mismatches, 0);
}

TEST_CASE("quantize: binary is sign with absmean scale") {
    auto w = Tensor<f32_t>::from_values({1, 4}, {0.0f, -3.0f, 1.0f, -0.0f});
    auto b = quantize_binary(w);
    CHECK_NEAR(b.scale(0), 1.0f, 1e-6);
    CHECK_EQ(b.get_q({0, 0}), int8_t{1});  // sign(0) = +1
    CHECK_EQ(b.get_q({0, 1}), int8_t{-1});
    CHECK_EQ(b.get_q({0, 2}), int8_t{1});
    CHECK_EQ(b.get_q({0, 3}), int8_t{1});  // -0.0 is not < 0
}

TEST_CASE("quantize: dequantize gives q * scale") {
    auto w = randn({3, 70}, 3);
    auto q = quantize_ternary(w);
    auto d = dequantize(q);
    REQUIRE_EQ(d.shape(), w.shape());
    for (int64_t r = 0; r < 3; ++r)
        for (int64_t j = 0; j < 70; ++j) CHECK_EQ(d.get({r, j}), q.get({r, j}));
    auto db = dequantize(quantize_binary(w));
    for (int64_t j = 0; j < 70; ++j) CHECK_EQ(db.get({0, j}) < 0.0f, w.get({0, j}) < 0.0f);
}

TEST_CASE("quantize: quantize_into reuses memory (training loop pattern)") {
    auto latent = randn({8, 100}, 4);
    auto packed = Tensor<ternary_t>::allocate(latent.shape());
    const auto* mem = packed.data();

    for (int step = 0; step < 3; ++step) {
        // stand-in for an optimizer step on the f32 latent weights
        for (int64_t i = 0; i < latent.numel(); ++i) latent.data()[i] *= 1.5f - 0.4f * static_cast<float>(step);
        quantize_into(packed, latent);
        CHECK(packed.data() == mem);
        auto fresh = quantize_ternary(latent);
        int mismatches = 0;
        for (int64_t r = 0; r < 8; ++r)
            for (int64_t j = 0; j < 100; ++j) mismatches += packed.get_q({r, j}) != fresh.get_q({r, j});
        CHECK_EQ(mismatches, 0);
    }
    CHECK_THROWS_AS(quantize_into(packed, randn({8, 99}, 5)), Error);
}

TEST_CASE("quantize: strided f32 source") {
    auto w = randn({64, 6}, 6);
    auto wt = w.transpose(0, 1);  // [6, 64], last stride 6
    auto q = quantize_ternary(wt);
    auto q_ref = quantize_ternary(wt.contiguous());
    int mismatches = 0;
    for (int64_t r = 0; r < 6; ++r)
        for (int64_t j = 0; j < 64; ++j) mismatches += q.get_q({r, j}) != q_ref.get_q({r, j});
    CHECK_EQ(mismatches, 0);
}

TEST_CASE("quantize: memory footprint vs f32") {
    auto w = randn({256, 1024}, 7);
    auto t = quantize_ternary(w);
    auto b = quantize_binary(w);
    // payload only (scales excluded): ternary = 2 bits, binary = 1 bit
    CHECK_EQ(w.nbytes() / (t.nbytes() - 256 * 4), 16);
    CHECK_EQ(w.nbytes() / (b.nbytes() - 256 * 4), 32);
}
