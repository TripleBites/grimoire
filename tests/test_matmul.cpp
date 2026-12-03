// Every matmul kernel checked against an independent get()-based reference,
// over sizes that straddle 64-bit word boundaries.

#include "grim_test.hpp"
#include "test_util.hpp"

using namespace grim;
using grim::test::max_rel_err;
using grim::test::randn;
using grim::test::ref_matmul_nt;

namespace {
constexpr int64_t kSizesK[] = {1, 7, 63, 64, 65, 128, 200};
constexpr double kTol = 1e-4;
}  // namespace

TEST_CASE("matmul_nt: f32 x f32") {
    for (int64_t K : kSizesK) {
        auto a = randn({5, K}, 10);
        auto b = randn({7, K}, 11);
        CHECK(max_rel_err(matmul_nt(a, b), ref_matmul_nt(a, b)) < kTol);
    }
}

TEST_CASE("matmul_nt: strided views and strided output") {
    auto a = randn({40, 6}, 12).transpose(0, 1);  // [6, 40]
    auto b = randn({9, 40}, 13);
    auto ref = ref_matmul_nt(a, b);
    CHECK(max_rel_err(matmul_nt(a, b), ref) < kTol);

    auto out_t = Tensor<f32_t>::allocate({9, 6});
    auto out = out_t.transpose(0, 1);  // write into a transposed view
    matmul_nt(out, a, b);
    CHECK(max_rel_err(out, ref) < kTol);
}

TEST_CASE("matmul_nt: bf16 and mixed dense") {
    auto a = cast<bf16_t>(randn({4, 65}, 14));
    auto b = randn({3, 65}, 15);
    CHECK(max_rel_err(matmul_nt(a, b), ref_matmul_nt(a, b)) < kTol);
    CHECK(max_rel_err(matmul_nt(a, a), ref_matmul_nt(a, a)) < kTol);
}

TEST_CASE("matmul_nt: f32 x ternary") {
    for (int64_t K : kSizesK) {
        auto x = randn({6, K}, 20);
        auto w = quantize_ternary(randn({9, K}, 21));
        CHECK(max_rel_err(matmul_nt(x, w), ref_matmul_nt(x, w)) < kTol);
    }
}

TEST_CASE("matmul_nt: f32 x binary") {
    for (int64_t K : kSizesK) {
        auto x = randn({6, K}, 30);
        auto w = quantize_binary(randn({9, K}, 31));
        CHECK(max_rel_err(matmul_nt(x, w), ref_matmul_nt(x, w)) < kTol);
    }
}

TEST_CASE("matmul_nt: ternary x ternary") {
    for (int64_t K : kSizesK) {
        auto a = quantize_ternary(randn({6, K}, 40));
        auto b = quantize_ternary(randn({9, K}, 41), ScaleMode::PerTensor);
        CHECK(max_rel_err(matmul_nt(a, b), ref_matmul_nt(a, b)) < kTol);
    }
}

TEST_CASE("matmul_nt: binary x binary") {
    for (int64_t K : kSizesK) {
        auto a = quantize_binary(randn({6, K}, 50));
        auto b = quantize_binary(randn({9, K}, 51));
        CHECK(max_rel_err(matmul_nt(a, b), ref_matmul_nt(a, b)) < kTol);
    }
}

TEST_CASE("matmul_nt: ternary matches dequantize-then-f32") {
    // The packed kernel and the "unpack everything" path must agree.
    auto x = randn({8, 200}, 60);
    auto w = quantize_ternary(randn({16, 200}, 61));
    CHECK(max_rel_err(matmul_nt(x, w), matmul_nt(x, dequantize(w))) < kTol);
}

TEST_CASE("matmul_nt: packed weight row views") {
    auto x = randn({3, 100}, 70);
    auto w = quantize_ternary(randn({10, 100}, 71));
    auto w_part = w.slice(0, 4, 8);
    CHECK(max_rel_err(matmul_nt(x, w_part), ref_matmul_nt(x, w_part)) < kTol);
}

TEST_CASE("matmul_nt: shape and layout errors") {
    auto x = randn({3, 10}, 80);
    auto w = quantize_ternary(randn({4, 11}, 81));
    CHECK_THROWS_AS(matmul_nt(x, w), Error);
    auto bad_out = Tensor<f32_t>::allocate({4, 3});
    auto w_ok = quantize_ternary(randn({4, 10}, 82));
    CHECK_THROWS_AS(matmul_nt(bad_out, x, w_ok), Error);
    // packed kernels need x contiguous along K
    auto x_strided = randn({10, 3}, 83).transpose(0, 1);
    CHECK_THROWS_AS(matmul_nt(x_strided, w_ok), Error);
    CHECK(max_rel_err(matmul_nt(x_strided.contiguous(), w_ok), ref_matmul_nt(x_strided, w_ok)) < kTol);
}

TEST_CASE("matmul: dense A * B") {
    auto a = Tensor<f32_t>::from_values({2, 3}, {1, 2, 3, 4, 5, 6});
    auto b = Tensor<f32_t>::from_values({3, 2}, {7, 8, 9, 10, 11, 12});
    auto c = matmul(a, b);
    CHECK_EQ(c.get({0, 0}), 58.0f);
    CHECK_EQ(c.get({0, 1}), 64.0f);
    CHECK_EQ(c.get({1, 0}), 139.0f);
    CHECK_EQ(c.get({1, 1}), 154.0f);
    // A * B == A * (B^T)^T  via matmul_nt
    auto bt = b.transpose(0, 1).contiguous();
    CHECK(max_rel_err(matmul_nt(a, bt), c) < kTol);
    CHECK_THROWS_AS(matmul(a, a), Error);
}

TEST_CASE("matmul_nt: empty dims") {
    auto x = Tensor<f32_t>::allocate({0, 8});
    auto w = quantize_ternary(randn({3, 8}, 90));
    auto y = matmul_nt(x, w);
    CHECK_EQ(y.shape(), (Shape{0, 3}));
}
