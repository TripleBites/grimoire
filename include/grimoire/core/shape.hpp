#pragma once
// Shape: a small, fixed-capacity list of dimensions. Lives inline (no heap).

#include <array>
#include <cstdint>
#include <initializer_list>
#include <ostream>
#include <span>
#include <string>

#include "grimoire/core/check.hpp"

namespace grim {

inline constexpr int kMaxRank = 6;

// Strides use the same inline storage. Units depend on the tensor's dtype
// (elements for dense tensors, storage words for packed tensors).
using Strides = std::array<int64_t, kMaxRank>;

class Shape {
public:
    Shape() = default;

    Shape(std::initializer_list<int64_t> dims)
        : Shape(std::span<const int64_t>(dims.begin(), dims.size())) {}

    explicit Shape(std::span<const int64_t> dims) {
        GRIM_CHECK(dims.size() <= static_cast<size_t>(kMaxRank),
                   "rank " + std::to_string(dims.size()) + " exceeds kMaxRank (" +
                       std::to_string(kMaxRank) + ")");
        rank_ = static_cast<int>(dims.size());
        for (int i = 0; i < rank_; ++i) {
            GRIM_CHECK(dims[i] >= 0, "negative dimension " + std::to_string(dims[i]));
            d_[i] = dims[i];
        }
    }

    int rank() const { return rank_; }

    int64_t operator[](int i) const {
        GRIM_CHECK(i >= 0 && i < rank_, "dim " + std::to_string(i) + " out of range for rank " +
                                            std::to_string(rank_));
        return d_[i];
    }

    void set(int i, int64_t v) {
        GRIM_CHECK(i >= 0 && i < rank_, "dim index out of range");
        GRIM_CHECK(v >= 0, "negative dimension");
        d_[i] = v;
    }

    // Last dimension (the contiguous / packed one). Requires rank >= 1.
    int64_t last() const { return (*this)[rank_ - 1]; }

    // Product of all dims; 1 for a rank-0 (scalar) shape.
    int64_t numel() const {
        int64_t n = 1;
        for (int i = 0; i < rank_; ++i) n *= d_[i];
        return n;
    }

    std::span<const int64_t> dims() const { return {d_.data(), static_cast<size_t>(rank_)}; }

    bool operator==(const Shape& o) const {
        if (rank_ != o.rank_) return false;
        for (int i = 0; i < rank_; ++i)
            if (d_[i] != o.d_[i]) return false;
        return true;
    }

    std::string str() const {
        std::string s = "[";
        for (int i = 0; i < rank_; ++i) {
            if (i) s += ", ";
            s += std::to_string(d_[i]);
        }
        return s + "]";
    }

private:
    std::array<int64_t, kMaxRank> d_{};
    int rank_ = 0;
};

inline std::ostream& operator<<(std::ostream& os, const Shape& s) { return os << s.str(); }

}  // namespace grim
