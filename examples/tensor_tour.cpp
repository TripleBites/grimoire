// A quick tour: one f32 weight matrix, three storage formats, one matmul API,
// and the latent-weights pattern for training low-bit layers.

#include <chrono>
#include <cstdio>
#include <random>

#include "grimoire/grimoire.hpp"

using namespace grim;

static Tensor<f32_t> randn(const Shape& s, uint32_t seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> d(0.0f, 1.0f);
    auto t = Tensor<f32_t>::allocate(s);
    for (int64_t i = 0; i < s.numel(); ++i) t.data()[i] = d(rng);
    return t;
}

template <class F>
static double time_ms(F&& f, int reps = 5) {
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < reps; ++i) f();
    const auto t1 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count() / reps;
}

int main() {
    const int64_t in = 1024, out = 1024, batch = 8;

    auto w_f32 = randn({out, in}, 1);
    auto w_bf16 = cast<bf16_t>(w_f32);
    auto w_tern = quantize_ternary(w_f32);
    auto w_bin = quantize_binary(w_f32);
    auto x = randn({batch, in}, 2);

    std::printf("weights [%lld x %lld]\n", static_cast<long long>(out), static_cast<long long>(in));
    std::printf("  f32     %8lld bytes\n", static_cast<long long>(w_f32.nbytes()));
    std::printf("  bf16    %8lld bytes\n", static_cast<long long>(w_bf16.nbytes()));
    std::printf("  ternary %8lld bytes\n", static_cast<long long>(w_tern.nbytes()));
    std::printf("  binary  %8lld bytes\n\n", static_cast<long long>(w_bin.nbytes()));

    // Same call, different kernels picked at compile time.
    auto y = Tensor<f32_t>::allocate({batch, out});
    std::printf("matmul_nt  x[%lld x %lld] * W^T  (reference scalar kernels)\n",
                static_cast<long long>(batch), static_cast<long long>(in));
    std::printf("  f32     %7.2f ms\n", time_ms([&] { matmul_nt(y, x, w_f32); }));
    std::printf("  ternary %7.2f ms\n", time_ms([&] { matmul_nt(y, x, w_tern); }));
    std::printf("  binary  %7.2f ms\n\n", time_ms([&] { matmul_nt(y, x, w_bin); }));

    // Training pattern: f32 latent weights are what the optimizer updates;
    // the packed copy is refreshed in place every forward pass.
    auto latent = w_f32.clone();
    auto packed = Tensor<ternary_t>::allocate(latent.shape());
    for (int step = 0; step < 3; ++step) {
        quantize_into(packed, latent);   // forward uses packed
        matmul_nt(y, x, packed);
        // ... backward: straight-through estimator sends dL/dW to `latent` ...
        for (int64_t i = 0; i < latent.numel(); ++i) latent.data()[i] *= 0.99f;
    }
    std::printf("QAT loop ran 3 steps; packed buffer reused, y[0,0] = %.4f\n", y.get({0, 0}));
    return 0;
}
