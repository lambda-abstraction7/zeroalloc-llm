#include "tinyinfer/core/arena_allocator.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <utility>
#include <vector>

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

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                                   \
        }                                                                                   \
    } while (false)

#define CHECK_RETURN(expr)                                                                  \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                                   \
            return;                                                                         \
        }                                                                                   \
    } while (false)

using tinyinfer::ArenaAllocator;
using tinyinfer::ArenaError;

constexpr std::uint8_t pattern_byte(std::size_t alloc_index, std::size_t byte_index) noexcept {
    return static_cast<std::uint8_t>((alloc_index * 131U + byte_index * 17U + 0x5AU) & 0xFFU);
}

struct alignas(128) OverAligned128 {
    std::array<std::uint8_t, 128> data;
};

struct alignas(256) OverAligned256 {
    std::array<std::uint8_t, 256> data;
};

void test_create_validation() {
    auto zero = ArenaAllocator::create(0);
    CHECK(!zero.has_value());
    CHECK(zero.error() == ArenaError::InvalidCapacity);

    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    auto overflow_max = ArenaAllocator::create(kMax);
    CHECK(!overflow_max.has_value());
    CHECK(overflow_max.error() == ArenaError::Overflow);

    auto overflow_edge = ArenaAllocator::create(kMax - ArenaAllocator::kBaseAlignment + 2);
    CHECK(!overflow_edge.has_value());
    CHECK(overflow_edge.error() == ArenaError::Overflow);

    auto ok = ArenaAllocator::create(1);
    CHECK_RETURN(ok.has_value());
    CHECK(ok->capacity() == ArenaAllocator::kBaseAlignment);
    CHECK(ok->used() == 0);
    CHECK(ok->high_water_mark() == 0);

    auto first = ok->alloc<std::byte>(1);
    CHECK_RETURN(first.has_value());
    const auto base_addr = reinterpret_cast<std::uintptr_t>(first->data());
    CHECK(base_addr % ArenaAllocator::kBaseAlignment == 0);
}

void test_random_allocations() {
    constexpr std::size_t kNumAllocs = 10000;
    constexpr std::size_t kArenaBytes = 8U * 1024U * 1024U;

    auto arena_res = ArenaAllocator::create(kArenaBytes);
    CHECK_RETURN(arena_res.has_value());
    ArenaAllocator& arena = *arena_res;

    struct Record {
        std::uintptr_t start = 0;
        std::size_t size = 0;
        std::size_t index = 0;
        std::byte* ptr = nullptr;
    };

    std::vector<Record> records;
    records.reserve(kNumAllocs);

    std::mt19937_64 rng{0x54494E59494E4652ULL};
    std::uniform_int_distribution<std::size_t> size_dist(1, 512);

    std::uintptr_t slab_start = 0;
    for (std::size_t i = 0; i < kNumAllocs; ++i) {
        const std::size_t n = size_dist(rng);
        auto span_res = arena.alloc<std::byte>(n);
        CHECK_RETURN(span_res.has_value());
        CHECK(span_res->size() == n);

        const auto addr = reinterpret_cast<std::uintptr_t>(span_res->data());
        if (i == 0) {
            slab_start = addr;
            CHECK(slab_start % ArenaAllocator::kBaseAlignment == 0);
        }

        CHECK(addr % ArenaAllocator::kDefaultAlignment == 0);
        CHECK(addr >= slab_start);
        CHECK(n <= arena.capacity());
        CHECK(addr - slab_start <= arena.capacity() - n);

        for (std::size_t j = 0; j < n; ++j) {
            (*span_res)[j] = static_cast<std::byte>(pattern_byte(i, j));
        }

        records.push_back(Record{addr, n, i, span_res->data()});
    }

    CHECK(arena.used() <= arena.capacity());
    CHECK(arena.high_water_mark() == arena.used());

    // Sort ranges by start address to prove zero overlap across all 10,000 allocations.
    auto sorted = records;
    std::sort(sorted.begin(), sorted.end(), [](const Record& a, const Record& b) {
        return a.start < b.start;
    });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        CHECK(sorted[i - 1].start + sorted[i - 1].size <= sorted[i].start);
    }

    // Verify no allocation corrupted any earlier or later allocation's bytes.
    for (const Record& rec : records) {
        for (std::size_t j = 0; j < rec.size; ++j) {
            CHECK(rec.ptr[j] == static_cast<std::byte>(pattern_byte(rec.index, j)));
        }
    }
}

void test_custom_and_over_alignments() {
    auto arena_res = ArenaAllocator::create(128U * 1024U);
    CHECK_RETURN(arena_res.has_value());
    ArenaAllocator& arena = *arena_res;

    // Misalign the current offset before each aligned allocation.
    auto pad1 = arena.alloc<std::byte>(1, 1);
    CHECK_RETURN(pad1.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(pad1->data()) % 64 == 0);

    auto a128 = arena.alloc<std::byte>(17, 128);
    CHECK_RETURN(a128.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(a128->data()) % 128 == 0);

    auto a256 = arena.alloc<std::byte>(3, 256);
    CHECK_RETURN(a256.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(a256->data()) % 256 == 0);

    auto a16384 = arena.alloc<std::byte>(1, 16384);
    CHECK_RETURN(a16384.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(a16384->data()) % 16384 == 0);

    // Over-aligned T must exceed both default alignment and smaller requested alignment.
    auto oa128 = arena.alloc<OverAligned128>(2);
    CHECK_RETURN(oa128.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(oa128->data()) % alignof(OverAligned128) == 0);
    (*oa128)[0].data[0] = 0xAB;
    (*oa128)[1].data[127] = 0xCD;
    CHECK((*oa128)[0].data[0] == 0xAB);
    CHECK((*oa128)[1].data[127] == 0xCD);

    auto pad2 = arena.alloc<std::byte>(5);
    CHECK_RETURN(pad2.has_value());

    auto oa256 = arena.alloc<OverAligned256>(1, 16);
    CHECK_RETURN(oa256.has_value());
    CHECK(reinterpret_cast<std::uintptr_t>(oa256->data()) % alignof(OverAligned256) == 0);
    (*oa256)[0].data[255] = 0xEF;
    CHECK((*oa256)[0].data[255] == 0xEF);
}

void test_errors_and_edge_cases() {
    auto arena_res = ArenaAllocator::create(ArenaAllocator::kBaseAlignment);
    CHECK_RETURN(arena_res.has_value());
    ArenaAllocator& arena = *arena_res;

    // count == 0 succeeds without consuming bytes.
    auto empty0 = arena.alloc<std::uint64_t>(0);
    CHECK(empty0.has_value());
    CHECK(empty0->empty());
    CHECK(arena.used() == 0);
    CHECK(arena.high_water_mark() == 0);

    // Bad alignments fail without modifying the arena (even when count == 0).
    for (const std::size_t bad : {std::size_t{0}, std::size_t{3}, std::size_t{6},
                                  std::size_t{63}, std::size_t{65}, std::size_t{100},
                                  std::size_t{192}, std::size_t{16383}}) {
        auto r1 = arena.alloc<std::byte>(16, bad);
        CHECK(!r1.has_value());
        CHECK(r1.error() == ArenaError::InvalidAlignment);
        auto r0 = arena.alloc<std::byte>(0, bad);
        CHECK(!r0.has_value());
        CHECK(r0.error() == ArenaError::InvalidAlignment);
    }
    CHECK(arena.used() == 0);
    CHECK(arena.high_water_mark() == 0);

    // Allocate a small block, then test that overflow and OOM leave state unchanged.
    auto initial = arena.alloc<std::byte>(100);
    CHECK_RETURN(initial.has_value());
    CHECK(arena.used() == 100);
    CHECK(arena.high_water_mark() == 100);

    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    auto ovf1 = arena.alloc<std::uint64_t>(kMax / sizeof(std::uint64_t) + 1);
    CHECK(!ovf1.has_value());
    CHECK(ovf1.error() == ArenaError::Overflow);
    auto ovf2 = arena.alloc<std::uint64_t>(kMax);
    CHECK(!ovf2.has_value());
    CHECK(ovf2.error() == ArenaError::Overflow);
    CHECK(arena.used() == 100);
    CHECK(arena.high_water_mark() == 100);

    auto oom = arena.alloc<std::byte>(ArenaAllocator::kBaseAlignment);
    CHECK(!oom.has_value());
    CHECK(oom.error() == ArenaError::OutOfMemory);
    CHECK(arena.used() == 100);
    CHECK(arena.high_water_mark() == 100);

    // Exact fit after padding: next allocation starts at offset 128.
    const std::size_t exact_remaining = arena.capacity() - 128;
    auto exact = arena.alloc<std::byte>(exact_remaining);
    CHECK_RETURN(exact.has_value());
    CHECK(arena.used() == arena.capacity());
    CHECK(arena.high_water_mark() == arena.capacity());

    // Zero-count allocation still succeeds when full.
    auto empty_full = arena.alloc<std::uint32_t>(0);
    CHECK(empty_full.has_value());
    CHECK(empty_full->empty());
    CHECK(arena.used() == arena.capacity());

    // Any nonzero allocation now fails with OOM without changing state.
    auto one_more = arena.alloc<std::byte>(1);
    CHECK(!one_more.has_value());
    CHECK(one_more.error() == ArenaError::OutOfMemory);
    CHECK(arena.used() == arena.capacity());
    CHECK(arena.high_water_mark() == arena.capacity());

    // Full-slab exact fit from offset 0.
    auto full_res = ArenaAllocator::create(ArenaAllocator::kBaseAlignment);
    CHECK_RETURN(full_res.has_value());
    auto all_bytes = full_res->alloc<std::byte>(ArenaAllocator::kBaseAlignment);
    CHECK_RETURN(all_bytes.has_value());
    CHECK(full_res->used() == ArenaAllocator::kBaseAlignment);
    auto spill = full_res->alloc<std::byte>(1);
    CHECK(!spill.has_value());
    CHECK(spill.error() == ArenaError::OutOfMemory);
}

void test_nested_mark_reset() {
    auto arena_res = ArenaAllocator::create(64U * 1024U);
    CHECK_RETURN(arena_res.has_value());
    ArenaAllocator& arena = *arena_res;

    const auto m0 = arena.mark();
    auto a1 = arena.alloc<std::uint32_t>(10);
    CHECK_RETURN(a1.has_value());
    const std::size_t after_a = arena.used();

    const auto m1 = arena.mark();
    auto b1 = arena.alloc<std::uint32_t>(25);
    CHECK_RETURN(b1.has_value());
    const std::size_t after_b = arena.used();

    const auto m2 = arena.mark();
    auto c1 = arena.alloc<std::uint32_t>(40);
    CHECK_RETURN(c1.has_value());
    const std::size_t peak = arena.used();
    CHECK(arena.high_water_mark() == peak);

    // Rewind inner level.
    arena.reset(m2);
    CHECK(arena.used() == after_b);
    CHECK(arena.high_water_mark() == peak);
    auto c2 = arena.alloc<std::uint32_t>(40);
    CHECK_RETURN(c2.has_value());
    CHECK(c2->data() == c1->data());

    // Rewind middle level.
    arena.reset(m1);
    CHECK(arena.used() == after_a);
    CHECK(arena.high_water_mark() == peak);
    auto b2 = arena.alloc<std::uint32_t>(25);
    CHECK_RETURN(b2.has_value());
    CHECK(b2->data() == b1->data());
    auto c3 = arena.alloc<std::uint32_t>(40);
    CHECK_RETURN(c3.has_value());
    CHECK(c3->data() == c1->data());

    // Rewind outer level to zero.
    arena.reset(m0);
    CHECK(arena.used() == 0);
    CHECK(arena.high_water_mark() == peak);
    auto a2 = arena.alloc<std::uint32_t>(10);
    CHECK_RETURN(a2.has_value());
    CHECK(a2->data() == a1->data());
}

void test_move_semantics() {
    auto a_res = ArenaAllocator::create(32U * 1024U);
    CHECK_RETURN(a_res.has_value());
    ArenaAllocator a = std::move(*a_res);

    const std::size_t orig_cap = a.capacity();
    const auto m0 = a.mark();
    auto data_res = a.alloc<std::uint64_t>(8);
    CHECK_RETURN(data_res.has_value());
    for (std::size_t i = 0; i < data_res->size(); ++i) {
        (*data_res)[i] = 0x1000ULL + i;
    }
    const std::size_t orig_used = a.used();
    const std::uint64_t* const orig_ptr = data_res->data();

    // Move construction.
    ArenaAllocator b(std::move(a));
    CHECK(a.capacity() == 0);
    CHECK(a.used() == 0);
    CHECK(a.high_water_mark() == 0);
    auto moved_from_alloc = a.alloc<std::byte>(1);
    CHECK(!moved_from_alloc.has_value());
    CHECK(moved_from_alloc.error() == ArenaError::OutOfMemory);
    auto moved_from_zero = a.alloc<std::byte>(0);
    CHECK(moved_from_zero.has_value());
    CHECK(moved_from_zero->empty());
    a.reset(a.mark());

    CHECK(b.capacity() == orig_cap);
    CHECK(b.used() == orig_used);
    CHECK(b.high_water_mark() == orig_used);
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK(orig_ptr[i] == 0x1000ULL + i);
    }

    // Move assignment over an existing live arena (must not leak old slab).
    auto c_res = ArenaAllocator::create(16U * 1024U);
    CHECK_RETURN(c_res.has_value());
    ArenaAllocator c = std::move(*c_res);
    auto c_scratch = c.alloc<std::byte>(200);
    CHECK_RETURN(c_scratch.has_value());

    c = std::move(b);
    CHECK(b.capacity() == 0);
    CHECK(b.used() == 0);
    CHECK(b.high_water_mark() == 0);
    CHECK(c.capacity() == orig_cap);
    CHECK(c.used() == orig_used);
    CHECK(c.high_water_mark() == orig_used);
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK(orig_ptr[i] == 0x1000ULL + i);
    }

    // Self-move assignment via pointer indirection to avoid -Wself-move.
    ArenaAllocator* self_ptr = &c;
    c = std::move(*self_ptr);
    CHECK(c.capacity() == orig_cap);
    CHECK(c.used() == orig_used);
    CHECK(c.high_water_mark() == orig_used);
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK(orig_ptr[i] == 0x1000ULL + i);
    }

    c.reset(m0);
    auto realloc_res = c.alloc<std::uint64_t>(8);
    CHECK_RETURN(realloc_res.has_value());
    CHECK(realloc_res->data() == orig_ptr);
}

#if defined(TINYINFER_HAS_ASAN)
void test_asan_poisoning() {
    auto arena_res = ArenaAllocator::create(ArenaAllocator::kBaseAlignment);
    CHECK_RETURN(arena_res.has_value());
    ArenaAllocator& arena = *arena_res;

    // Allocate 13 bytes at offset 0 -> [0, 13) live, [13, 64) padding.
    auto a = arena.alloc<std::byte>(13);
    CHECK_RETURN(a.has_value());
    const auto m_after_a = arena.mark();

    for (std::size_t i = 0; i < 13; ++i) {
        CHECK(__asan_address_is_poisoned(a->data() + i) == 0);
    }

    // Allocate 32 bytes -> starts at offset 64 -> [64, 96) live.
    auto b = arena.alloc<std::byte>(32);
    CHECK_RETURN(b.has_value());
    const auto m_after_b = arena.mark();

    CHECK(b->data() - a->data() == 64);
    for (std::size_t i = 13; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(a->data() + i) != 0);
    }
    for (std::size_t i = 0; i < 32; ++i) {
        CHECK(__asan_address_is_poisoned(b->data() + i) == 0);
    }

    // Allocate 64 bytes -> starts at offset 128 -> [96, 128) padding, [128, 192) live.
    auto c = arena.alloc<std::byte>(64);
    CHECK_RETURN(c.has_value());
    CHECK(c->data() - b->data() == 64);
    for (std::size_t i = 32; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(b->data() + i) != 0);
    }
    for (std::size_t i = 0; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(c->data() + i) == 0);
    }

    // Reset to aligned marker after b: c must become poisoned, b remains live.
    arena.reset(m_after_b);
    for (std::size_t i = 0; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(c->data() + i) != 0);
    }
    for (std::size_t i = 0; i < 32; ++i) {
        CHECK(__asan_address_is_poisoned(b->data() + i) == 0);
    }

    // Re-allocating c must unpoison the reused range.
    auto c2 = arena.alloc<std::byte>(64);
    CHECK_RETURN(c2.has_value());
    CHECK(c2->data() == c->data());
    for (std::size_t i = 0; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(c2->data() + i) == 0);
    }

    // Reset to unaligned marker after a (offset 13): b and c become poisoned, a stays live.
    arena.reset(m_after_a);
    for (std::size_t i = 0; i < 13; ++i) {
        CHECK(__asan_address_is_poisoned(a->data() + i) == 0);
    }
    for (std::size_t i = 13; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(a->data() + i) != 0);
    }
    for (std::size_t i = 0; i < 32; ++i) {
        CHECK(__asan_address_is_poisoned(b->data() + i) != 0);
    }
    for (std::size_t i = 0; i < 64; ++i) {
        CHECK(__asan_address_is_poisoned(c->data() + i) != 0);
    }
}
#endif

}  // namespace

int main() {
    test_create_validation();
    test_random_allocations();
    test_custom_and_over_alignments();
    test_errors_and_edge_cases();
    test_nested_mark_reset();
    test_move_semantics();

#if defined(TINYINFER_HAS_ASAN)
    test_asan_poisoning();
    std::puts("ASan poisoning checks executed.");
#endif

#if defined(__cpp_lib_start_lifetime_as) && __cpp_lib_start_lifetime_as >= 202207L
    std::puts("Object lifetime path: std::start_lifetime_as_array");
#else
    std::puts("Object lifetime path: std::uninitialized_default_construct_n (fallback)");
#endif

    if (g_failures != 0) {
        std::fprintf(stderr, "ArenaAllocator tests FAILED (%d failures).\n", g_failures);
        return 1;
    }

    std::puts("TinyInfer ArenaAllocator tests passed.");
    return 0;
}
