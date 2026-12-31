#include "tinyinfer/core/arena_allocator.hpp"

#include <cstdlib>
#include <stdlib.h>
#include <utility>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TINYINFER_HAS_ASAN 1
#endif
#endif
#if !defined(TINYINFER_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#define TINYINFER_HAS_ASAN 1
#endif

#if defined(TINYINFER_HAS_ASAN)
#include <sanitizer/asan_interface.h>
#endif

namespace tinyinfer {
namespace {

inline void asan_poison(void* addr, std::size_t size) noexcept {
#if defined(TINYINFER_HAS_ASAN)
    if (addr != nullptr && size > 0) {
        ASAN_POISON_MEMORY_REGION(addr, size);
    }
#else
    (void)addr;
    (void)size;
#endif
}

inline void asan_unpoison(void* addr, std::size_t size) noexcept {
#if defined(TINYINFER_HAS_ASAN)
    if (addr != nullptr && size > 0) {
        ASAN_UNPOISON_MEMORY_REGION(addr, size);
    }
#else
    (void)addr;
    (void)size;
#endif
}

}  // namespace

ArenaAllocator::ArenaAllocator(std::byte* base, std::size_t capacity) noexcept
    : base_(base), capacity_(capacity) {}

std::expected<ArenaAllocator, ArenaError> ArenaAllocator::create(
    std::size_t capacity_bytes) noexcept {
    if (capacity_bytes == 0) {
        return std::unexpected(ArenaError::InvalidCapacity);
    }

    constexpr std::size_t kRoundMask = kBaseAlignment - 1;
    if (capacity_bytes > std::numeric_limits<std::size_t>::max() - kRoundMask) {
        return std::unexpected(ArenaError::Overflow);
    }
    const std::size_t rounded_capacity = (capacity_bytes + kRoundMask) & ~kRoundMask;

    void* raw = nullptr;
    const int rc = ::posix_memalign(&raw, kBaseAlignment, rounded_capacity);
    if (rc != 0 || raw == nullptr) {
        return std::unexpected(ArenaError::OutOfMemory);
    }

    asan_poison(raw, rounded_capacity);
    return ArenaAllocator(static_cast<std::byte*>(raw), rounded_capacity);
}

ArenaAllocator::ArenaAllocator(ArenaAllocator&& other) noexcept
    : base_(std::exchange(other.base_, nullptr)),
      capacity_(std::exchange(other.capacity_, 0)),
      offset_(std::exchange(other.offset_, 0)),
      high_water_mark_(std::exchange(other.high_water_mark_, 0)) {}

ArenaAllocator& ArenaAllocator::operator=(ArenaAllocator&& other) noexcept {
    if (this == &other) {
        return *this;
    }

    release();
    base_ = std::exchange(other.base_, nullptr);
    capacity_ = std::exchange(other.capacity_, 0);
    offset_ = std::exchange(other.offset_, 0);
    high_water_mark_ = std::exchange(other.high_water_mark_, 0);
    return *this;
}

ArenaAllocator::~ArenaAllocator() noexcept {
    release();
}

void ArenaAllocator::release() noexcept {
    if (base_ != nullptr) {
        // Restore shadow memory before returning the slab to the heap allocator.
        asan_unpoison(base_, capacity_);
        std::free(base_);
        base_ = nullptr;
    }
    capacity_ = 0;
    offset_ = 0;
    high_water_mark_ = 0;
}

std::expected<std::byte*, ArenaError> ArenaAllocator::alloc_bytes(
    std::size_t byte_count,
    std::size_t alignment) noexcept {
    if (!std::has_single_bit(alignment)) {
        return std::unexpected(ArenaError::InvalidAlignment);
    }
    if (base_ == nullptr) {
        return std::unexpected(ArenaError::OutOfMemory);
    }

    // Align the absolute address rather than just offset_.
    const std::uintptr_t base_addr = reinterpret_cast<std::uintptr_t>(base_);
    if (offset_ > std::numeric_limits<std::uintptr_t>::max() - base_addr) {
        return std::unexpected(ArenaError::Overflow);
    }
    const std::uintptr_t current_addr = base_addr + offset_;

    const std::size_t align_mask = alignment - 1;
    if constexpr (sizeof(std::size_t) > sizeof(std::uintptr_t)) {
        if (align_mask > std::numeric_limits<std::uintptr_t>::max()) {
            return std::unexpected(ArenaError::Overflow);
        }
    }
    const std::uintptr_t mask = static_cast<std::uintptr_t>(align_mask);
    if (current_addr > std::numeric_limits<std::uintptr_t>::max() - mask) {
        return std::unexpected(ArenaError::Overflow);
    }
    const std::uintptr_t aligned_addr = (current_addr + mask) & ~mask;
    const std::size_t padding = static_cast<std::size_t>(aligned_addr - current_addr);

    const std::size_t remaining = capacity_ - offset_;
    if (padding > remaining || byte_count > remaining - padding) {
        return std::unexpected(ArenaError::OutOfMemory);
    }

    const std::size_t aligned_offset = offset_ + padding;
    const std::size_t new_offset = aligned_offset + byte_count;
    std::byte* const ptr = base_ + aligned_offset;

    // Unpoison only the payload handed out; alignment padding stays poisoned.
    asan_unpoison(ptr, byte_count);

    offset_ = new_offset;
    high_water_mark_ = std::max(high_water_mark_, offset_);
    return ptr;
}

void ArenaAllocator::reset(Marker marker) noexcept {
    if (marker.offset_ > offset_) {
        std::abort();
    }
    if (base_ != nullptr && offset_ > marker.offset_) {
        asan_poison(base_ + marker.offset_, offset_ - marker.offset_);
    }
    offset_ = marker.offset_;
}

}  // namespace tinyinfer
