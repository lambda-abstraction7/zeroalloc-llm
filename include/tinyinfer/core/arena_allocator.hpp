#ifndef TINYINFER_CORE_ARENA_ALLOCATOR_HPP
#define TINYINFER_CORE_ARENA_ALLOCATOR_HPP

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <version>

namespace tinyinfer {

enum class ArenaError : std::uint8_t {
    InvalidCapacity,
    InvalidAlignment,
    Overflow,
    OutOfMemory,
};

// Fixed-capacity bump allocator backed by a single 16 KiB-aligned slab.
// Move-only; never grows and never runs element destructors.
class ArenaAllocator {
public:
    static constexpr std::size_t kBaseAlignment = 16384;
    static constexpr std::size_t kDefaultAlignment = 64;

    class Marker {
    public:
        Marker(const Marker&) noexcept = default;
        Marker& operator=(const Marker&) noexcept = default;
        Marker(Marker&&) noexcept = default;
        Marker& operator=(Marker&&) noexcept = default;
        ~Marker() noexcept = default;

    private:
        friend class ArenaAllocator;
        explicit constexpr Marker(std::size_t offset) noexcept : offset_(offset) {}
        std::size_t offset_ = 0;
    };

    [[nodiscard]] static std::expected<ArenaAllocator, ArenaError> create(
        std::size_t capacity_bytes) noexcept;

    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    ArenaAllocator(ArenaAllocator&& other) noexcept;
    ArenaAllocator& operator=(ArenaAllocator&& other) noexcept;
    ~ArenaAllocator() noexcept;

    // Allocates count objects of T aligned to max(alignment, 64, alignof(T)).
    // O(1), noexcept; leaves the arena unchanged on failure.
    template <typename T>
    [[nodiscard]] std::expected<std::span<T>, ArenaError> alloc(
        std::size_t count,
        std::size_t alignment = kDefaultAlignment) noexcept {
        static_assert(std::is_trivially_default_constructible_v<T>,
                      "ArenaAllocator::alloc requires trivially default-constructible T.");
        static_assert(std::is_trivially_destructible_v<T>,
                      "ArenaAllocator::alloc requires trivially destructible T.");

        if (!std::has_single_bit(alignment)) {
            return std::unexpected(ArenaError::InvalidAlignment);
        }
        if (count == 0) {
            return std::span<T>{};
        }
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            return std::unexpected(ArenaError::Overflow);
        }

        const std::size_t effective_align =
            std::max({alignment, kDefaultAlignment, alignof(T)});
        const std::size_t byte_count = count * sizeof(T);

        const auto raw = alloc_bytes(byte_count, effective_align);
        if (!raw) {
            return std::unexpected(raw.error());
        }

#if defined(__cpp_lib_start_lifetime_as) && __cpp_lib_start_lifetime_as >= 202207L
        T* const ptr = std::start_lifetime_as_array<T>(*raw, count);
#else
        T* const ptr = static_cast<T*>(static_cast<void*>(*raw));
        std::uninitialized_default_construct_n(ptr, count);
#endif
        return std::span<T>(ptr, count);
    }

    [[nodiscard]] Marker mark() const noexcept { return Marker{offset_}; }

    // Rewinds the bump offset to marker in O(1).
    // Aborts unconditionally if marker is beyond the current offset (even with NDEBUG).
    void reset(Marker marker) noexcept;

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t used() const noexcept { return offset_; }
    [[nodiscard]] std::size_t high_water_mark() const noexcept { return high_water_mark_; }

private:
    ArenaAllocator(std::byte* base, std::size_t capacity) noexcept;

    [[nodiscard]] std::expected<std::byte*, ArenaError> alloc_bytes(
        std::size_t byte_count,
        std::size_t alignment) noexcept;

    void release() noexcept;

    std::byte* base_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t offset_ = 0;
    std::size_t high_water_mark_ = 0;
};

}  // namespace tinyinfer

#endif  // TINYINFER_CORE_ARENA_ALLOCATOR_HPP
