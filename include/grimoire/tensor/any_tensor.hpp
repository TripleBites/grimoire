#pragma once
// AnyTensor: runtime-typed handle for the edges of the system (model parameter
// lists, serialization, Python bindings). Inside kernels, use Tensor<D>.
//
//   AnyTensor t = quantize_ternary(w);
//   t.visit([](auto& typed) { /* typed is Tensor<D> for the real D */ });

#include <utility>
#include <variant>

#include "grimoire/tensor/tensor.hpp"

namespace grim {

// Add new dtypes here and every visit() site must handle them (or use a generic lambda).
using TensorVariant = std::variant<Tensor<f32_t>, Tensor<bf16_t>, Tensor<i8_t>,
                                   Tensor<ternary_t>, Tensor<binary_t>>;

class AnyTensor {
public:
    AnyTensor() = default;

    template <DTypeTraits D>
    AnyTensor(Tensor<D> t) : v_(std::move(t)) {}  // NOLINT: implicit on purpose

    DType dtype() const {
        return std::visit([](const auto& t) { return std::decay_t<decltype(t)>::dtype_id(); }, v_);
    }
    const Shape& shape() const {
        return std::visit([](const auto& t) -> const Shape& { return t.shape(); }, v_);
    }
    bool defined() const {
        return std::visit([](const auto& t) { return t.defined(); }, v_);
    }
    int64_t nbytes() const {
        return std::visit([](const auto& t) { return t.nbytes(); }, v_);
    }

    template <DTypeTraits D>
    bool is() const {
        return std::holds_alternative<Tensor<D>>(v_);
    }

    template <DTypeTraits D>
    Tensor<D>& as() {
        GRIM_CHECK(is<D>(), "AnyTensor holds " + std::string(dtype_name(dtype())) + ", not " +
                                std::string(dtype_name(D::id)));
        return std::get<Tensor<D>>(v_);
    }
    template <DTypeTraits D>
    const Tensor<D>& as() const {
        GRIM_CHECK(is<D>(), "AnyTensor holds " + std::string(dtype_name(dtype())) + ", not " +
                                std::string(dtype_name(D::id)));
        return std::get<Tensor<D>>(v_);
    }

    template <class F>
    decltype(auto) visit(F&& f) {
        return std::visit(std::forward<F>(f), v_);
    }
    template <class F>
    decltype(auto) visit(F&& f) const {
        return std::visit(std::forward<F>(f), v_);
    }

private:
    TensorVariant v_;
};

}  // namespace grim
