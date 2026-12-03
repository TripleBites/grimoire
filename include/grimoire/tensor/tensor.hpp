#pragma once
// Tensor<D>: shape + strides + shared buffer, statically typed by a dtype trait.
//
// Design rules (see README):
//   * No math in here. Ops are free functions in grimoire/ops/.
//   * Dense tensors: arbitrary strided views (slice, transpose, reshape).
//   * Packed tensors: packed along the LAST dim. Rows are padded to whole 64-bit
//     words and padding bits are ALWAYS zero. Views may only slice outer dims;
//     there is no transpose view.
//   * Packed tensors carry float scales (per row, or one per tensor).
//     get() returns the dequantized value q * scale; get_q() returns raw q.
//   * Element access (at/get/set) is bounds-checked and slow. Kernels use row_ptr().

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <type_traits>

#include "grimoire/core/buffer.hpp"
#include "grimoire/core/check.hpp"
#include "grimoire/core/shape.hpp"
#include "grimoire/tensor/dtype.hpp"

namespace grim {

enum class ScaleMode : uint8_t { PerTensor, PerRow };

namespace detail {

struct NoScales {};

struct Scales {
    std::shared_ptr<Buffer> buf;
    float* data = nullptr;
    Strides strides{};  // per outer dim, in floats. All zero for PerTensor.
    ScaleMode mode = ScaleMode::PerRow;
};

template <class D>
using ScaleStore = std::conditional_t<D::packed, Scales, NoScales>;

inline constexpr int64_t words_for(int64_t cols, int64_t lanes) { return (cols + lanes - 1) / lanes; }

// Product of all dims except the last; 1 for rank 0.
inline int64_t outer_count(const Shape& s) {
    int64_t n = 1;
    for (int d = 0; d + 1 < s.rank(); ++d) n *= s[d];
    return n;
}

inline Strides row_major(const Shape& s, int64_t innermost) {
    Strides st{};
    int64_t acc = innermost;
    for (int d = s.rank() - 1; d >= 0; --d) {
        st[d] = acc;
        acc *= s[d];
    }
    return st;
}

}  // namespace detail

template <DTypeTraits D>
class Tensor {
public:
    using dtype = D;
    using storage = typename D::storage;
    static constexpr bool is_packed = D::packed;

    Tensor() = default;

    // ================================================================ creation
    // Dense: zero-filled, row-major.
    static Tensor allocate(const Shape& shape)
        requires DenseDType<D>
    {
        Tensor t;
        t.shape_ = shape;
        t.strides_ = detail::row_major(shape, 1);
        t.buf_ = Buffer::make(static_cast<size_t>(shape.numel()) * sizeof(storage));
        t.data_ = static_cast<storage*>(t.buf_->data());
        return t;
    }

    // Packed: all-zero bits (ternary = all 0, binary = all +1), scales = 1.
    static Tensor allocate(const Shape& shape, ScaleMode mode = ScaleMode::PerRow)
        requires PackedDType<D>
    {
        GRIM_CHECK(shape.rank() >= 1, "packed tensors need rank >= 1");
        Tensor t;
        t.shape_ = shape;
        t.strides_ = packed_strides(shape);
        const int64_t rows = detail::outer_count(shape);
        const int64_t rw = detail::words_for(shape.last(), D::lanes);
        t.buf_ = Buffer::make(static_cast<size_t>(rows * D::planes * rw) * sizeof(storage));
        t.data_ = static_cast<storage*>(t.buf_->data());

        auto& sc = t.scales_;
        sc.mode = mode;
        const int64_t nscales = (mode == ScaleMode::PerRow) ? std::max<int64_t>(rows, 1) : 1;
        sc.buf = Buffer::make(static_cast<size_t>(nscales) * sizeof(float));
        sc.data = static_cast<float*>(sc.buf->data());
        std::fill_n(sc.data, nscales, 1.0f);
        if (mode == ScaleMode::PerRow) sc.strides = outer_row_major(shape);
        return t;
    }

    static Tensor zeros(const Shape& shape)
        requires DenseDType<D>
    {
        return allocate(shape);
    }

    static Tensor full(const Shape& shape, float value)
        requires DenseDType<D>
    {
        Tensor t = allocate(shape);
        std::fill_n(t.data_, shape.numel(), D::from_float(value));
        return t;
    }

    // Row-major values, converted with D::from_float.
    static Tensor from_floats(const Shape& shape, std::span<const float> values)
        requires DenseDType<D>
    {
        GRIM_CHECK(static_cast<int64_t>(values.size()) == shape.numel(),
                   "got " + std::to_string(values.size()) + " values for shape " + shape.str());
        Tensor t = allocate(shape);
        for (size_t i = 0; i < values.size(); ++i) t.data_[i] = D::from_float(values[i]);
        return t;
    }

    static Tensor from_values(const Shape& shape, std::initializer_list<float> values)
        requires DenseDType<D>
    {
        return from_floats(shape, std::span<const float>(values.begin(), values.size()));
    }

    // ================================================================ info
    bool defined() const { return buf_ != nullptr; }
    static constexpr DType dtype_id() { return D::id; }
    const Shape& shape() const { return shape_; }
    int rank() const { return shape_.rank(); }
    int64_t dim(int i) const { return shape_[i]; }
    int64_t numel() const { return shape_.numel(); }
    const Strides& strides() const { return strides_; }
    int64_t stride(int i) const {
        GRIM_CHECK(i >= 0 && i < rank(), "stride index out of range");
        return strides_[i];
    }
    storage* data() { return data_; }
    const storage* data() const { return data_; }
    const std::shared_ptr<Buffer>& buffer() const { return buf_; }
    bool shares_memory(const Tensor& o) const { return buf_ && buf_ == o.buf_; }

    // "Rows" = every index of the outer dims; "cols" = the last dim.
    int64_t rows() const { return detail::outer_count(shape_); }
    int64_t cols() const { return rank() == 0 ? 1 : shape_.last(); }

    // Dense: element stride of the last dim. Kernels usually want this to be 1.
    int64_t last_stride() const
        requires DenseDType<D>
    {
        return rank() == 0 ? 1 : strides_[rank() - 1];
    }

    // Packed: 64-bit words per bit-plane per row.
    int64_t row_words() const
        requires PackedDType<D>
    {
        return detail::words_for(cols(), D::lanes);
    }

    // Start of row r (r in [0, rows())). For packed tensors the row holds
    // `planes` consecutive bit-planes of row_words() words each.
    storage* row_ptr(int64_t r) { return data_ + row_offset(r); }
    const storage* row_ptr(int64_t r) const { return data_ + row_offset(r); }

    // Logical bytes used (ignores 64-byte allocation rounding).
    int64_t nbytes() const {
        if constexpr (D::packed) {
            const int64_t ns = scales_.mode == ScaleMode::PerRow ? rows() : 1;
            return rows() * D::planes * row_words() * int64_t{sizeof(storage)} +
                   ns * int64_t{sizeof(float)};
        } else {
            return numel() * int64_t{sizeof(storage)};
        }
    }

    bool is_contiguous() const {
        Strides expect{};
        if constexpr (D::packed) expect = packed_strides(shape_);
        else expect = detail::row_major(shape_, 1);
        for (int d = 0; d < rank(); ++d)
            if (shape_[d] > 1 && strides_[d] != expect[d]) return false;
        return true;
    }

    // ================================================================ scales (packed)
    ScaleMode scale_mode() const
        requires PackedDType<D>
    {
        return scales_.mode;
    }
    float scale(int64_t r) const
        requires PackedDType<D>
    {
        check_row(r);
        return scales_.data[unravel(r, scales_.strides)];
    }
    void set_scale(int64_t r, float s)
        requires PackedDType<D>
    {
        check_row(r);
        scales_.data[unravel(r, scales_.strides)] = s;
    }

    // ================================================================ elements (slow path)
    storage& at(std::initializer_list<int64_t> idx)
        requires DenseDType<D>
    {
        return data_[dense_offset(idx)];
    }
    const storage& at(std::initializer_list<int64_t> idx) const
        requires DenseDType<D>
    {
        return data_[dense_offset(idx)];
    }

    // Value as float. Packed: dequantized q * scale.
    float get(std::initializer_list<int64_t> idx) const {
        if constexpr (D::packed) {
            const Loc l = packed_locate(idx);
            return static_cast<float>(D::read(data_ + l.word_off, row_words(), l.j)) *
                   scales_.data[l.scale_off];
        } else {
            return D::to_float(data_[dense_offset(idx)]);
        }
    }

    void set(std::initializer_list<int64_t> idx, float v)
        requires DenseDType<D>
    {
        data_[dense_offset(idx)] = D::from_float(v);
    }

    // Raw quantized value (-1/0/+1 for ternary, -1/+1 for binary).
    int8_t get_q(std::initializer_list<int64_t> idx) const
        requires PackedDType<D>
    {
        const Loc l = packed_locate(idx);
        return D::read(data_ + l.word_off, row_words(), l.j);
    }
    void set_q(std::initializer_list<int64_t> idx, int q)
        requires PackedDType<D>
    {
        GRIM_CHECK(D::valid_q(q), "value " + std::to_string(q) + " is not valid for " +
                                      std::string(dtype_name(D::id)));
        const Loc l = packed_locate(idx);
        D::write(data_ + l.word_off, row_words(), l.j, q);
    }

    // ================================================================ views (share memory)
    Tensor slice(int dim, int64_t begin, int64_t end) const {
        GRIM_CHECK(dim >= 0 && dim < rank(), "slice dim out of range");
        GRIM_CHECK(0 <= begin && begin <= end && end <= shape_[dim],
                   "slice [" + std::to_string(begin) + ", " + std::to_string(end) +
                       ") out of range for dim of size " + std::to_string(shape_[dim]));
        if constexpr (D::packed)
            GRIM_CHECK(dim != rank() - 1,
                       "cannot slice the packed (last) dim; dequantize or repack instead");
        Tensor t = *this;
        t.shape_.set(dim, end - begin);
        t.data_ += begin * strides_[dim];
        if constexpr (D::packed) t.scales_.data += begin * scales_.strides[dim];
        return t;
    }

    Tensor transpose(int a, int b) const
        requires DenseDType<D>
    {
        GRIM_CHECK(a >= 0 && a < rank() && b >= 0 && b < rank(), "transpose dims out of range");
        Tensor t = *this;
        int64_t dims[kMaxRank];
        for (int d = 0; d < rank(); ++d) dims[d] = shape_[d];
        std::swap(dims[a], dims[b]);
        t.shape_ = Shape(std::span<const int64_t>(dims, static_cast<size_t>(rank())));
        std::swap(t.strides_[a], t.strides_[b]);
        return t;
    }

    // Contiguous tensors only. Packed tensors must keep the last dim.
    Tensor reshape(const Shape& s) const {
        GRIM_CHECK(s.numel() == numel(), "reshape " + shape_.str() + " -> " + s.str() +
                                             " changes the element count");
        GRIM_CHECK(is_contiguous(), "reshape needs a contiguous tensor; call contiguous() first");
        Tensor t = *this;
        t.shape_ = s;
        if constexpr (D::packed) {
            GRIM_CHECK(s.rank() >= 1 && s.last() == cols() && detail::outer_count(s) == rows(),
                       "packed reshape must keep the last dim");
            t.strides_ = packed_strides(s);
            if (scales_.mode == ScaleMode::PerRow) t.scales_.strides = outer_row_major(s);
        } else {
            t.strides_ = detail::row_major(s, 1);
        }
        return t;
    }

    // ================================================================ copies
    Tensor clone() const {
        if constexpr (D::packed) {
            Tensor t = allocate(shape_, scales_.mode);
            const size_t row_bytes = static_cast<size_t>(D::planes * row_words()) * sizeof(storage);
            for (int64_t r = 0; r < rows(); ++r) {
                std::memcpy(t.row_ptr(r), row_ptr(r), row_bytes);
                t.set_scale(r, scale(r));
            }
            return t;
        } else {
            Tensor t = allocate(shape_);
            const int64_t C = cols(), ls = last_stride();
            for (int64_t r = 0; r < rows(); ++r) {
                const storage* src = row_ptr(r);
                storage* dst = t.row_ptr(r);
                for (int64_t j = 0; j < C; ++j) dst[j] = src[j * ls];
            }
            return t;
        }
    }

    Tensor contiguous() const { return is_contiguous() ? *this : clone(); }

private:
    struct Loc {
        int64_t word_off, scale_off, j;
    };

    static Strides packed_strides(const Shape& s) {
        // Outer dims step in words; last dim "stride" is 1 bit (informational).
        Strides st{};
        const int64_t row_stride = D::planes * detail::words_for(s.last(), D::lanes);
        int64_t acc = row_stride;
        for (int d = s.rank() - 2; d >= 0; --d) {
            st[d] = acc;
            acc *= s[d];
        }
        st[s.rank() - 1] = 1;
        return st;
    }

    // Row-major strides over the outer dims only (one slot per row).
    static Strides outer_row_major(const Shape& s) {
        Strides st{};
        int64_t acc = 1;
        for (int d = s.rank() - 2; d >= 0; --d) {
            st[d] = acc;
            acc *= s[d];
        }
        return st;
    }

    void check_row(int64_t r) const {
        GRIM_CHECK(r >= 0 && r < rows(),
                   "row " + std::to_string(r) + " out of range (rows = " + std::to_string(rows()) + ")");
    }

    // Offset of row r using the given outer-dim strides.
    int64_t unravel(int64_t r, const Strides& st) const {
        int64_t off = 0;
        for (int d = rank() - 2; d >= 0; --d) {
            const int64_t n = shape_[d];
            off += (r % n) * st[d];
            r /= n;
        }
        return off;
    }

    int64_t row_offset(int64_t r) const {
        check_row(r);
        return unravel(r, strides_);
    }

    void check_index(std::initializer_list<int64_t> idx) const {
        GRIM_CHECK(static_cast<int>(idx.size()) == rank(),
                   "index has " + std::to_string(idx.size()) + " coords, tensor rank is " +
                       std::to_string(rank()));
        int d = 0;
        for (int64_t i : idx) {
            GRIM_CHECK(i >= 0 && i < shape_[d], "index " + std::to_string(i) + " out of bounds for dim " +
                                                    std::to_string(d) + " of shape " + shape_.str());
            ++d;
        }
    }

    int64_t dense_offset(std::initializer_list<int64_t> idx) const {
        check_index(idx);
        int64_t off = 0;
        int d = 0;
        for (int64_t i : idx) off += i * strides_[d++];
        return off;
    }

    Loc packed_locate(std::initializer_list<int64_t> idx) const {
        check_index(idx);
        Loc l{0, 0, 0};
        int d = 0;
        for (int64_t i : idx) {
            if (d == rank() - 1) {
                l.j = i;
            } else {
                l.word_off += i * strides_[d];
                l.scale_off += i * scales_.strides[d];
            }
            ++d;
        }
        return l;
    }

    Shape shape_;
    Strides strides_{};
    std::shared_ptr<Buffer> buf_;
    storage* data_ = nullptr;
    GRIM_NO_UNIQUE_ADDRESS detail::ScaleStore<D> scales_{};
};

}  // namespace grim
