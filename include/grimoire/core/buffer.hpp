#pragma once
// Buffer: one 64-byte aligned, zero-filled allocation. Tensors share Buffers
// through shared_ptr so views are cheap and never dangle.

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>

namespace grim {

class Buffer {
public:
    static constexpr std::size_t kAlign = 64;  // cache line; also fits AVX-512 loads

    explicit Buffer(std::size_t bytes) : size_(bytes) {
        capacity_ = std::max<std::size_t>(kAlign, (bytes + kAlign - 1) / kAlign * kAlign);
        data_ = ::operator new(capacity_, std::align_val_t{kAlign});
        // Zero everything, including the tail. Packed tensors rely on this:
        // padding bits must always be zero.
        std::memset(data_, 0, capacity_);
    }

    ~Buffer() { ::operator delete(data_, std::align_val_t{kAlign}); }

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    static std::shared_ptr<Buffer> make(std::size_t bytes) {
        return std::make_shared<Buffer>(bytes);
    }

    void* data() { return data_; }
    const void* data() const { return data_; }
    std::size_t size() const { return size_; }          // bytes requested
    std::size_t capacity() const { return capacity_; }  // bytes allocated

private:
    void* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

}  // namespace grim
