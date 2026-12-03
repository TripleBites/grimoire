// AnyTensor: runtime-typed handle for mixed-dtype collections.

#include <vector>

#include "grim_test.hpp"
#include "test_util.hpp"

using namespace grim;
using grim::test::randn;

TEST_CASE("any: holds any dtype and reports it") {
    std::vector<AnyTensor> params;
    params.emplace_back(randn({4, 8}, 1));
    params.emplace_back(cast<bf16_t>(randn({4, 8}, 2)));
    params.emplace_back(quantize_ternary(randn({4, 8}, 3)));
    params.emplace_back(quantize_binary(randn({4, 8}, 4)));

    CHECK_EQ(params[0].dtype(), DType::F32);
    CHECK_EQ(params[1].dtype(), DType::BF16);
    CHECK_EQ(params[2].dtype(), DType::Ternary);
    CHECK_EQ(params[3].dtype(), DType::Binary);
    for (const auto& p : params) CHECK_EQ(p.shape(), (Shape{4, 8}));

    CHECK(params[2].is<ternary_t>());
    CHECK(!params[2].is<f32_t>());
    CHECK_EQ(params[2].as<ternary_t>().row_words(), 1);
    CHECK_THROWS_AS(params[2].as<f32_t>(), Error);
}

TEST_CASE("any: visit dispatches to the typed tensor") {
    AnyTensor a = quantize_ternary(randn({2, 100}, 5));
    const bool packed = a.visit([](const auto& t) { return std::decay_t<decltype(t)>::is_packed; });
    CHECK(packed);

    // A typical edge-of-system use: total parameter memory.
    std::vector<AnyTensor> params{randn({10, 10}, 6), quantize_binary(randn({10, 64}, 7))};
    int64_t total = 0;
    for (const auto& p : params) total += p.nbytes();
    CHECK_EQ(total, 10 * 10 * 4 + (10 * 8 + 10 * 4));
}

TEST_CASE("any: default is undefined") {
    AnyTensor a;
    CHECK(!a.defined());
}
