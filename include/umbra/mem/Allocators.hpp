#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace umbra::mem {

inline constexpr std::size_t kCacheLineSize = 64u;

[[nodiscard]] constexpr bool is_power_of_two(std::size_t value) noexcept {
    return value != 0u && (value & (value - 1u)) == 0u;
}

[[nodiscard]] constexpr std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    if (alignment <= 1u) {
        return value;
    }
    const std::size_t mask = alignment - 1u;
    return (value + mask) & ~mask;
}

[[nodiscard]] inline void* aligned_alloc_bytes(std::size_t alignment, std::size_t size) noexcept {
    if (size == 0u) {
        return nullptr;
    }
    const std::size_t eff_align = alignment < alignof(void*) ? alignof(void*) : alignment;
    assert(is_power_of_two(eff_align) && "aligned_alloc_bytes alignment must be a power of two");
    if (!is_power_of_two(eff_align)) {
        return nullptr;
    }
    if (size > std::numeric_limits<std::size_t>::max() - (eff_align - 1u)) {
        return nullptr;
    }
    const std::size_t aligned_size = align_up(size, eff_align);
#if defined(_WIN32)
    return ::_aligned_malloc(aligned_size, eff_align);
#else
    return std::aligned_alloc(eff_align, aligned_size);
#endif
}

inline void aligned_free_bytes(void* ptr) noexcept {
    if (ptr == nullptr) {
        return;
    }
#if defined(_WIN32)
    ::_aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

class FrameArena {
public:
    explicit FrameArena(std::size_t capacity_bytes = 4u * 1024u * 1024u) noexcept {
        constexpr std::size_t kMaxCapacity = std::numeric_limits<std::size_t>::max() - (kCacheLineSize - 1u);
        const std::size_t clamped = std::clamp(capacity_bytes, kCacheLineSize, kMaxCapacity);
        capacity_ = align_up(clamped, kCacheLineSize);
        for (std::size_t i = 0u; i < buffers_.size(); ++i) {
            buffers_[i] = static_cast<std::byte*>(aligned_alloc_bytes(kCacheLineSize, capacity_));
            offsets_[i] = 0u;
        }
    }

    ~FrameArena() noexcept {
        for (std::byte* ptr : buffers_) {
            aligned_free_bytes(ptr);
        }
    }

    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;

    FrameArena(FrameArena&& other) noexcept
        : buffers_(other.buffers_),
          offsets_(other.offsets_),
          capacity_(other.capacity_),
          active_buffer_(other.active_buffer_),
          peak_bytes_(other.peak_bytes_) {
        other.buffers_ = {nullptr, nullptr};
        other.offsets_ = {0u, 0u};
        other.capacity_ = 0u;
        other.active_buffer_ = 0u;
        other.peak_bytes_ = 0u;
    }

    FrameArena& operator=(FrameArena&& other) noexcept {
        if (this != &other) {
            for (std::byte* ptr : buffers_) {
                aligned_free_bytes(ptr);
            }
            buffers_ = other.buffers_;
            offsets_ = other.offsets_;
            capacity_ = other.capacity_;
            active_buffer_ = other.active_buffer_;
            peak_bytes_ = other.peak_bytes_;
            other.buffers_ = {nullptr, nullptr};
            other.offsets_ = {0u, 0u};
            other.capacity_ = 0u;
            other.active_buffer_ = 0u;
            other.peak_bytes_ = 0u;
        }
        return *this;
    }

    [[nodiscard]] void* alloc(std::size_t size, std::size_t alignment = kCacheLineSize) noexcept {
        std::byte* base = buffers_[active_buffer_];
        if (base == nullptr) {
            return nullptr;
        }
        const std::size_t eff_align = alignment == 0u ? 1u : alignment;
        assert(is_power_of_two(eff_align) && "FrameArena alignment must be a power of two");
        if (!is_power_of_two(eff_align)) {
            return nullptr;
        }

        const auto base_addr = reinterpret_cast<std::uintptr_t>(base);
        const std::uintptr_t current_addr = base_addr + offsets_[active_buffer_];
        const auto align_mask = static_cast<std::uintptr_t>(eff_align - 1u);
        if (current_addr > std::numeric_limits<std::uintptr_t>::max() - align_mask) {
            return nullptr;
        }
        const std::uintptr_t aligned_addr = (current_addr + align_mask) & ~align_mask;
        const std::size_t aligned_offset = static_cast<std::size_t>(aligned_addr - base_addr);

        if (size > capacity_ || aligned_offset > capacity_ - size) {
            return nullptr;
        }

        offsets_[active_buffer_] = aligned_offset + size;
        if (offsets_[active_buffer_] > peak_bytes_) {
            peak_bytes_ = offsets_[active_buffer_];
        }
        return base + aligned_offset;
    }

    template <typename T>
    [[nodiscard]] T* alloc_array(std::size_t count) noexcept(std::is_nothrow_default_constructible_v<T>) {
        static_assert(
            std::is_trivially_destructible_v<T>,
            "FrameArena::alloc_array requires trivially destructible T because reset/swap_buffers do not invoke destructors");
        if (count == 0u) {
            return nullptr;
        }
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            return nullptr;
        }
        void* raw = alloc(sizeof(T) * count, std::max<std::size_t>(alignof(T), 1u));
        if (raw == nullptr) {
            return nullptr;
        }
        T* typed = static_cast<T*>(raw);
        std::uninitialized_value_construct_n(typed, count);
        return typed;
    }

    void reset() noexcept {
        offsets_[active_buffer_] = 0u;
    }

    void swap_buffers() noexcept {
        active_buffer_ ^= 1u;
        offsets_[active_buffer_] = 0u;
    }

    [[nodiscard]] std::size_t used_bytes() const noexcept {
        return offsets_[active_buffer_];
    }

    [[nodiscard]] std::size_t peak_bytes() const noexcept {
        return peak_bytes_;
    }

    [[nodiscard]] std::size_t capacity_bytes() const noexcept {
        return capacity_;
    }

    [[nodiscard]] std::size_t active_buffer_index() const noexcept {
        return active_buffer_;
    }

private:
    std::array<std::byte*, 2u> buffers_{nullptr, nullptr};
    std::array<std::size_t, 2u> offsets_{0u, 0u};
    std::size_t capacity_ = 0u;
    std::size_t active_buffer_ = 0u;
    std::size_t peak_bytes_ = 0u;
};

template <typename T>
class PoolAllocator {
public:
    static constexpr std::size_t kBlockAlign = std::max<std::size_t>(alignof(T), alignof(std::uint32_t));
    static constexpr std::size_t kBufferAlign = std::max<std::size_t>(kCacheLineSize, kBlockAlign);
    static constexpr std::size_t kBlockStride = align_up(std::max<std::size_t>(sizeof(T), sizeof(std::uint32_t)), kBlockAlign);
    static constexpr std::uint32_t kInvalidIndex = std::numeric_limits<std::uint32_t>::max();

    explicit PoolAllocator(std::size_t capacity_count) noexcept
        : capacity_(capacity_count) {
        if (capacity_ == 0u) {
            return;
        }
        assert(capacity_ <= static_cast<std::size_t>(kInvalidIndex) && "PoolAllocator capacity exceeds 32-bit index range");
        if (capacity_ > static_cast<std::size_t>(kInvalidIndex) ||
            capacity_ > (std::numeric_limits<std::size_t>::max() - (kBufferAlign - 1u)) / kBlockStride) {
            capacity_ = 0u;
            return;
        }
        const std::size_t total_bytes = align_up(capacity_ * kBlockStride, kBufferAlign);
        buffer_ = static_cast<std::byte*>(aligned_alloc_bytes(kBufferAlign, total_bytes));
        if (buffer_ == nullptr) {
            capacity_ = 0u;
            return;
        }
        init_free_list();
    }

    ~PoolAllocator() noexcept {
        assert(active_count_ == 0u && "PoolAllocator destroyed with live allocations");
        aligned_free_bytes(buffer_);
    }

    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;

    PoolAllocator(PoolAllocator&& other) noexcept
        : buffer_(other.buffer_),
          capacity_(other.capacity_),
          active_count_(other.active_count_),
          free_head_(other.free_head_) {
        other.buffer_ = nullptr;
        other.capacity_ = 0u;
        other.active_count_ = 0u;
        other.free_head_ = kInvalidIndex;
    }

    PoolAllocator& operator=(PoolAllocator&& other) noexcept {
        if (this != &other) {
            aligned_free_bytes(buffer_);
            buffer_ = other.buffer_;
            capacity_ = other.capacity_;
            active_count_ = other.active_count_;
            free_head_ = other.free_head_;
            other.buffer_ = nullptr;
            other.capacity_ = 0u;
            other.active_count_ = 0u;
            other.free_head_ = kInvalidIndex;
        }
        return *this;
    }

    template <typename... Args>
    [[nodiscard]] T* allocate(Args&&... args) noexcept(std::is_nothrow_constructible_v<T, Args...>) {
        if (buffer_ == nullptr || free_head_ == kInvalidIndex) {
            return nullptr;
        }
        const std::uint32_t slot = free_head_;
        std::byte* slot_ptr = slot_address(slot);
        const std::uint32_t next_free = read_next_free(slot_ptr);

        T* constructed = nullptr;
        if constexpr (std::is_nothrow_constructible_v<T, Args...>) {
            constructed = std::construct_at(reinterpret_cast<T*>(slot_ptr), std::forward<Args>(args)...);
        } else {
            try {
                constructed = std::construct_at(reinterpret_cast<T*>(slot_ptr), std::forward<Args>(args)...);
            } catch (...) {
                // Restore intrusive free-list link so slot remains reusable if construction throws.
                write_next_free(slot_ptr, next_free);
                throw;
            }
        }
        free_head_ = next_free;
        ++active_count_;
        return constructed;
    }

    void deallocate(T* ptr) noexcept {
        if (ptr == nullptr || buffer_ == nullptr) {
            return;
        }
        assert(owns(ptr) && "Pointer does not belong to this PoolAllocator");
        auto* slot_ptr = reinterpret_cast<std::byte*>(ptr);
        const std::size_t byte_offset = static_cast<std::size_t>(slot_ptr - buffer_);
        assert((byte_offset % kBlockStride) == 0u && "Misaligned pointer passed to PoolAllocator::deallocate");

        std::destroy_at(ptr);

        const auto slot = static_cast<std::uint32_t>(byte_offset / kBlockStride);
        write_next_free(slot_ptr, free_head_);
        free_head_ = slot;
        assert(active_count_ > 0u);
        --active_count_;
    }

    [[nodiscard]] bool owns(const T* ptr) const noexcept {
        if (ptr == nullptr || buffer_ == nullptr) {
            return false;
        }
        const auto addr = reinterpret_cast<std::uintptr_t>(ptr);
        const auto start = reinterpret_cast<std::uintptr_t>(buffer_);
        const auto end = start + capacity_ * kBlockStride;
        return addr >= start && addr < end && ((addr - start) % kBlockStride == 0u);
    }

    [[nodiscard]] std::size_t active_count() const noexcept {
        return active_count_;
    }

    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }

private:
    [[nodiscard]] std::byte* slot_address(std::uint32_t index) const noexcept {
        return buffer_ + static_cast<std::size_t>(index) * kBlockStride;
    }

    static void write_next_free(std::byte* slot_ptr, std::uint32_t next_index) noexcept {
        std::memcpy(slot_ptr, &next_index, sizeof(next_index));
    }

    [[nodiscard]] static std::uint32_t read_next_free(const std::byte* slot_ptr) noexcept {
        std::uint32_t next_index = kInvalidIndex;
        std::memcpy(&next_index, slot_ptr, sizeof(next_index));
        return next_index;
    }

    void init_free_list() noexcept {
        for (std::size_t i = 0u; i < capacity_; ++i) {
            const std::uint32_t next =
                (i + 1u < capacity_) ? static_cast<std::uint32_t>(i + 1u) : kInvalidIndex;
            write_next_free(slot_address(static_cast<std::uint32_t>(i)), next);
        }
        free_head_ = 0u;
        active_count_ = 0u;
    }

    std::byte* buffer_ = nullptr;
    std::size_t capacity_ = 0u;
    std::size_t active_count_ = 0u;
    std::uint32_t free_head_ = kInvalidIndex;
};

} // namespace umbra::mem
