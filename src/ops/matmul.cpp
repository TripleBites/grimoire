#include "grimoire/ops/matmul.hpp"

#include <bit>

namespace grim {
namespace detail {

void check_matmul_nt(const Shape& out, const Shape& a, const Shape& b) {
    GRIM_CHECK(a.rank() == 2 && b.rank() == 2 && out.rank() == 2,
               "matmul_nt needs rank-2 tensors, got a " + a.str() + ", b " + b.str() + ", out " + out.str());
    GRIM_CHECK(a[1] == b[1], "matmul_nt inner dims differ: a " + a.str() + ", b " + b.str());
    GRIM_CHECK(out[0] == a[0] && out[1] == b[0],
               "matmul_nt out must be [" + std::to_string(a[0]) + ", " + std::to_string(b[0]) +
                   "], got " + out.str());
}

void check_matmul(const Shape& out, const Shape& a, const Shape& b) {
    GRIM_CHECK(a.rank() == 2 && b.rank() == 2 && out.rank() == 2,
               "matmul needs rank-2 tensors, got a " + a.str() + ", b " + b.str() + ", out " + out.str());
    GRIM_CHECK(a[1] == b[0], "matmul inner dims differ: a " + a.str() + ", b " + b.str());
    GRIM_CHECK(out[0] == a[0] && out[1] == b[1],
               "matmul out must be [" + std::to_string(a[0]) + ", " + std::to_string(b[1]) +
                   "], got " + out.str());
}

}  // namespace detail

namespace {

void require_unit_last_stride(const Tensor<f32_t>& t, const char* what) {
    GRIM_CHECK(t.last_stride() == 1,
               std::string(what) + " must be contiguous along its last dim; call contiguous() first");
}

inline float& out_at(Tensor<f32_t>& out, int64_t i, int64_t j) {
    return out.data()[i * out.stride(0) + j * out.stride(1)];
}

}  // namespace

// ---------------------------------------------------------------- f32 x ternary
void matmul_nt(Tensor<f32_t>& out, const Tensor<f32_t>& x, const Tensor<ternary_t>& w) {
    detail::check_matmul_nt(out.shape(), x.shape(), w.shape());
    require_unit_last_stride(x, "x");
    const int64_t M = x.dim(0), N = w.dim(0), W = w.row_words();

    for (int64_t i = 0; i < M; ++i) {
        const float* xr = x.row_ptr(i);
        for (int64_t j = 0; j < N; ++j) {
            const uint64_t* nz = w.row_ptr(j);
            const uint64_t* sg = nz + W;
            float acc = 0.0f;
            for (int64_t wi = 0; wi < W; ++wi) {
                const float* xb = xr + wi * 64;
                uint64_t pos = nz[wi] & ~sg[wi];
                uint64_t neg = nz[wi] & sg[wi];
                // Padding bits are zero, so we never index past K.
                while (pos) {
                    acc += xb[std::countr_zero(pos)];
                    pos &= pos - 1;
                }
                while (neg) {
                    acc -= xb[std::countr_zero(neg)];
                    neg &= neg - 1;
                }
            }
            out_at(out, i, j) = acc * w.scale(j);
        }
    }
}

// ---------------------------------------------------------------- f32 x binary
void matmul_nt(Tensor<f32_t>& out, const Tensor<f32_t>& x, const Tensor<binary_t>& w) {
    detail::check_matmul_nt(out.shape(), x.shape(), w.shape());
    require_unit_last_stride(x, "x");
    const int64_t M = x.dim(0), N = w.dim(0), K = x.dim(1), W = w.row_words();

    for (int64_t i = 0; i < M; ++i) {
        const float* xr = x.row_ptr(i);
        float total = 0.0f;
        for (int64_t k = 0; k < K; ++k) total += xr[k];
        for (int64_t j = 0; j < N; ++j) {
            const uint64_t* bits = w.row_ptr(j);
            float neg_sum = 0.0f;
            for (int64_t wi = 0; wi < W; ++wi) {
                const float* xb = xr + wi * 64;
                uint64_t neg = bits[wi];
                while (neg) {
                    neg_sum += xb[std::countr_zero(neg)];
                    neg &= neg - 1;
                }
            }
            out_at(out, i, j) = (total - 2.0f * neg_sum) * w.scale(j);
        }
    }
}

// ---------------------------------------------------------------- ternary x ternary
void matmul_nt(Tensor<f32_t>& out, const Tensor<ternary_t>& a, const Tensor<ternary_t>& b) {
    detail::check_matmul_nt(out.shape(), a.shape(), b.shape());
    const int64_t M = a.dim(0), N = b.dim(0), W = a.row_words();

    for (int64_t i = 0; i < M; ++i) {
        const uint64_t* a_nz = a.row_ptr(i);
        const uint64_t* a_sg = a_nz + W;
        const float sa = a.scale(i);
        for (int64_t j = 0; j < N; ++j) {
            const uint64_t* b_nz = b.row_ptr(j);
            const uint64_t* b_sg = b_nz + W;
            int64_t acc = 0;
            for (int64_t wi = 0; wi < W; ++wi) {
                const uint64_t both = a_nz[wi] & b_nz[wi];
                const uint64_t neg = both & (a_sg[wi] ^ b_sg[wi]);
                acc += std::popcount(both) - 2 * std::popcount(neg);
            }
            out_at(out, i, j) = static_cast<float>(acc) * sa * b.scale(j);
        }
    }
}

// ---------------------------------------------------------------- binary x binary
void matmul_nt(Tensor<f32_t>& out, const Tensor<binary_t>& a, const Tensor<binary_t>& b) {
    detail::check_matmul_nt(out.shape(), a.shape(), b.shape());
    const int64_t M = a.dim(0), N = b.dim(0), K = a.dim(1), W = a.row_words();

    for (int64_t i = 0; i < M; ++i) {
        const uint64_t* ab = a.row_ptr(i);
        const float sa = a.scale(i);
        for (int64_t j = 0; j < N; ++j) {
            const uint64_t* bb = b.row_ptr(j);
            int64_t diff = 0;
            for (int64_t wi = 0; wi < W; ++wi) diff += std::popcount(ab[wi] ^ bb[wi]);
            // Padding bits are zero in both, so they never count as a difference.
            out_at(out, i, j) = static_cast<float>(K - 2 * diff) * sa * b.scale(j);
        }
    }
}

}  // namespace grim
