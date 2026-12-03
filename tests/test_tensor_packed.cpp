// Packed Tensor<ternary_t> / Tensor<binary_t>: layout, element access, views,
// and the "padding bits are always zero" invariant.

#include "grim_test.hpp"
#include "grimoire/grimoire.hpp"

using namespace grim;

namespace {

// True if every bit past `cols` in every plane of every row is zero.
template <PackedDType D>
bool padding_is_zero(const Tensor<D>& t) {
    const int64_t W = t.row_words(), C = t.cols();
    const int64_t used = C % 64;
    if (used == 0) return true;
    const uint64_t pad_mask = ~((uint64_t{1} << used) - 1);
    for (int64_t r = 0; r < t.rows(); ++r)
        for (int p = 0; p < D::planes; ++p)
            if (t.row_ptr(r)[p * W + (W - 1)] & pad_mask) return false;
    return true;
}

}  // namespace

TEST_CASE("packed: ternary layout and sizes") {
    auto t = Tensor<ternary_t>::allocate({3, 130});
    CHECK_EQ(t.rows(), 3);
    CHECK_EQ(t.cols(), 130);
    CHECK_EQ(t.row_words(), 3);           // ceil(130 / 64)
    CHECK_EQ(t.stride(0), 2 * 3);         // 2 planes * 3 words
    CHECK_EQ(t.scale_mode(), ScaleMode::PerRow);
    CHECK_EQ(t.scale(2), 1.0f);
    CHECK(t.is_contiguous());
    CHECK_EQ(t.nbytes(), 3 * 2 * 3 * 8 + 3 * 4);
    CHECK_EQ(t.get_q({1, 129}), int8_t{0});
}

TEST_CASE("packed: ternary set_q/get_q round trip across word edges") {
    auto t = Tensor<ternary_t>::allocate({2, 130});
    const int64_t cols[] = {0, 1, 63, 64, 65, 127, 128, 129};
    int q = -1;
    for (int64_t j : cols) {
        t.set_q({1, j}, q);
        q = (q == 1) ? -1 : q + 1;
    }
    q = -1;
    for (int64_t j : cols) {
        CHECK_EQ(t.get_q({1, j}), static_cast<int8_t>(q));
        CHECK_EQ(t.get_q({0, j}), int8_t{0});  // other row untouched
        q = (q == 1) ? -1 : q + 1;
    }
    // Overwriting works in every direction.
    t.set_q({1, 64}, -1);
    t.set_q({1, 64}, 1);
    CHECK_EQ(t.get_q({1, 64}), int8_t{1});
    t.set_q({1, 64}, 0);
    CHECK_EQ(t.get_q({1, 64}), int8_t{0});

    CHECK(padding_is_zero(t));
    CHECK_THROWS_AS(t.set_q({0, 0}, 2), Error);
    CHECK_THROWS_AS(t.set_q({0, 130}, 1), Error);
}

TEST_CASE("packed: get() applies the scale") {
    auto t = Tensor<ternary_t>::allocate({2, 5});
    t.set_q({0, 1}, -1);
    t.set_q({1, 4}, 1);
    t.set_scale(0, 0.25f);
    t.set_scale(1, 3.0f);
    CHECK_EQ(t.get({0, 1}), -0.25f);
    CHECK_EQ(t.get({1, 4}), 3.0f);
    CHECK_EQ(t.get({1, 0}), 0.0f);
}

TEST_CASE("packed: per-tensor scale is shared by all rows") {
    auto t = Tensor<ternary_t>::allocate({4, 10}, ScaleMode::PerTensor);
    t.set_scale(0, 2.0f);
    CHECK_EQ(t.scale(3), 2.0f);
    CHECK_EQ(t.nbytes(), 4 * 2 * 1 * 8 + 4);
}

TEST_CASE("packed: binary defaults to +1 and has no zero") {
    auto b = Tensor<binary_t>::allocate({2, 70});
    CHECK_EQ(b.row_words(), 2);
    CHECK_EQ(b.stride(0), 2);  // 1 plane
    CHECK_EQ(b.get_q({0, 69}), int8_t{1});
    b.set_q({0, 69}, -1);
    CHECK_EQ(b.get_q({0, 69}), int8_t{-1});
    CHECK_EQ(b.get_q({1, 69}), int8_t{1});
    CHECK_THROWS_AS(b.set_q({0, 0}, 0), Error);
    CHECK(padding_is_zero(b));
}

TEST_CASE("packed: rank 3 rows and scales") {
    auto t = Tensor<ternary_t>::allocate({2, 3, 10});
    CHECK_EQ(t.rows(), 6);
    t.set_q({1, 2, 9}, -1);
    t.set_scale(5, 4.0f);  // row 5 == [1, 2]
    CHECK_EQ(t.get({1, 2, 9}), -4.0f);
    auto flat = t.reshape({6, 10});
    CHECK_EQ(flat.get({5, 9}), -4.0f);
    CHECK_THROWS_AS(t.reshape({2, 30}), Error);  // can't change the packed dim
}

TEST_CASE("packed: slicing rows is a view (with scales)") {
    auto t = Tensor<ternary_t>::allocate({4, 10});
    for (int64_t r = 0; r < 4; ++r) {
        t.set_q({r, 3}, (r % 2) ? -1 : 1);
        t.set_scale(r, static_cast<float>(r + 1));
    }
    auto v = t.slice(0, 1, 3);
    CHECK(v.shares_memory(t));
    CHECK_EQ(v.rows(), 2);
    CHECK_EQ(v.get({0, 3}), -2.0f);  // original row 1
    CHECK_EQ(v.get({1, 3}), 3.0f);   // original row 2
    v.set_q({1, 0}, -1);
    CHECK_EQ(t.get_q({2, 0}), int8_t{-1});

    // middle-dim slice of a rank-3 tensor: valid view, not contiguous
    auto t3 = Tensor<ternary_t>::allocate({2, 3, 10});
    t3.set_scale(4, 7.0f);  // [1, 1]
    t3.set_q({1, 1, 0}, 1);
    auto mid = t3.slice(1, 1, 2);
    CHECK_EQ(mid.shape(), (Shape{2, 1, 10}));
    CHECK(!mid.is_contiguous());
    CHECK_EQ(mid.get({1, 0, 0}), 7.0f);
    CHECK_EQ(mid.scale(1), 7.0f);

    CHECK_THROWS_AS(t.slice(1, 0, 5), Error);  // packed dim
}

TEST_CASE("packed: clone of a view is compact and deep") {
    auto t = Tensor<ternary_t>::allocate({2, 3, 70});
    t.set_q({1, 2, 69}, -1);
    t.set_scale(5, 0.5f);
    auto mid = t.slice(1, 2, 3);
    auto c = mid.clone();
    CHECK(c.is_contiguous());
    CHECK(!c.shares_memory(t));
    CHECK_EQ(c.get({1, 0, 69}), -0.5f);
    c.set_q({1, 0, 69}, 1);
    CHECK_EQ(t.get_q({1, 2, 69}), int8_t{-1});
}

TEST_CASE("packed: requires rank >= 1") {
    CHECK_THROWS_AS(Tensor<ternary_t>::allocate({}), Error);
}
