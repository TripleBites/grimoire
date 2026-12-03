// Dense Tensor<D>: creation, element access, views, copies.

#include "grim_test.hpp"
#include "grimoire/grimoire.hpp"

using namespace grim;

TEST_CASE("dense: allocate is zeroed and row-major") {
    auto t = Tensor<f32_t>::allocate({2, 3, 4});
    CHECK(t.defined());
    CHECK_EQ(t.numel(), 24);
    CHECK_EQ(t.stride(0), 12);
    CHECK_EQ(t.stride(1), 4);
    CHECK_EQ(t.stride(2), 1);
    CHECK_EQ(t.rows(), 6);
    CHECK_EQ(t.cols(), 4);
    CHECK(t.is_contiguous());
    CHECK_EQ(t.nbytes(), 24 * 4);
    bool zero = true;
    for (int64_t i = 0; i < t.numel(); ++i) zero = zero && t.data()[i] == 0.0f;
    CHECK(zero);
    CHECK(!Tensor<f32_t>().defined());
}

TEST_CASE("dense: from_values, get, set, at") {
    auto t = Tensor<f32_t>::from_values({2, 3}, {1, 2, 3, 4, 5, 6});
    CHECK_EQ(t.get({0, 0}), 1.0f);
    CHECK_EQ(t.get({1, 2}), 6.0f);
    t.set({1, 1}, 50.0f);
    CHECK_EQ(t.get({1, 1}), 50.0f);
    t.at({0, 1}) += 10.0f;
    CHECK_EQ(t.get({0, 1}), 12.0f);
    CHECK_THROWS_AS(t.get({2, 0}), Error);
    CHECK_THROWS_AS(t.get({0}), Error);
    CHECK_THROWS_AS((Tensor<f32_t>::from_values({2, 2}, {1, 2, 3})), Error);
}

TEST_CASE("dense: full and scalar") {
    auto t = Tensor<f32_t>::full({3}, 2.5f);
    CHECK_EQ(t.get({2}), 2.5f);
    auto s = Tensor<f32_t>::full({}, 7.0f);
    CHECK_EQ(s.rank(), 0);
    CHECK_EQ(s.numel(), 1);
    CHECK_EQ(s.get({}), 7.0f);
    CHECK_EQ(s.rows(), 1);
    CHECK_EQ(s.cols(), 1);
}

TEST_CASE("dense: bf16 and i8 storage") {
    auto b = Tensor<bf16_t>::from_values({2}, {1.5f, -3.0f});
    CHECK_EQ(b.get({0}), 1.5f);
    CHECK_EQ(b.get({1}), -3.0f);
    CHECK_EQ(b.nbytes(), 4);
    auto q = Tensor<i8_t>::from_values({3}, {1.4f, -200.0f, 99.0f});
    CHECK_EQ(q.get({0}), 1.0f);
    CHECK_EQ(q.get({1}), -128.0f);
    CHECK_EQ(q.nbytes(), 3);
}

TEST_CASE("dense: slice is a view") {
    auto t = Tensor<f32_t>::from_values({3, 4}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
    auto rows = t.slice(0, 1, 3);
    CHECK_EQ(rows.shape(), (Shape{2, 4}));
    CHECK_EQ(rows.get({0, 0}), 4.0f);
    CHECK(rows.shares_memory(t));
    CHECK(rows.is_contiguous());

    auto cols = t.slice(1, 1, 3);
    CHECK_EQ(cols.shape(), (Shape{3, 2}));
    CHECK_EQ(cols.get({2, 1}), 10.0f);
    CHECK(!cols.is_contiguous());

    cols.set({0, 0}, -1.0f);  // writes through to t
    CHECK_EQ(t.get({0, 1}), -1.0f);

    CHECK_THROWS_AS(t.slice(0, 2, 5), Error);
    CHECK_THROWS_AS(t.slice(2, 0, 1), Error);
}

TEST_CASE("dense: transpose is a view, contiguous() copies") {
    auto t = Tensor<f32_t>::from_values({2, 3}, {1, 2, 3, 4, 5, 6});
    auto tt = t.transpose(0, 1);
    CHECK_EQ(tt.shape(), (Shape{3, 2}));
    CHECK_EQ(tt.get({2, 1}), 6.0f);
    CHECK_EQ(tt.get({0, 1}), 4.0f);
    CHECK(tt.shares_memory(t));
    CHECK(!tt.is_contiguous());
    CHECK_THROWS_AS(tt.reshape({6}), Error);

    auto c = tt.contiguous();
    CHECK(c.is_contiguous());
    CHECK(!c.shares_memory(t));
    CHECK_EQ(c.get({2, 1}), 6.0f);
    CHECK_EQ(c.data()[1], 4.0f);  // row-major [[1,4],[2,5],[3,6]]

    auto same = t.contiguous();
    CHECK(same.shares_memory(t));  // already contiguous: no copy
}

TEST_CASE("dense: reshape") {
    auto t = Tensor<f32_t>::from_values({2, 3}, {1, 2, 3, 4, 5, 6});
    auto r = t.reshape({3, 2});
    CHECK(r.shares_memory(t));
    CHECK_EQ(r.get({2, 0}), 5.0f);
    auto flat = t.reshape({6});
    CHECK_EQ(flat.get({5}), 6.0f);
    CHECK_THROWS_AS(t.reshape({4, 2}), Error);
}

TEST_CASE("dense: clone is deep") {
    auto t = Tensor<f32_t>::from_values({2, 2}, {1, 2, 3, 4});
    auto c = t.clone();
    c.set({0, 0}, 9.0f);
    CHECK_EQ(t.get({0, 0}), 1.0f);
    CHECK(!c.shares_memory(t));
}

TEST_CASE("dense: cast f32 <-> bf16") {
    auto t = Tensor<f32_t>::from_values({2, 2}, {1.0f, -0.5f, 3.0f, 1000.0f});
    auto b = cast<bf16_t>(t);
    auto back = cast<f32_t>(b);
    for (int64_t i = 0; i < 2; ++i)
        for (int64_t j = 0; j < 2; ++j) CHECK_EQ(back.get({i, j}), t.get({i, j}));
    // cast of a strided view produces a contiguous result
    auto tv = cast<f32_t>(t.transpose(0, 1));
    CHECK(tv.is_contiguous());
    CHECK_EQ(tv.get({0, 1}), 3.0f);
}
