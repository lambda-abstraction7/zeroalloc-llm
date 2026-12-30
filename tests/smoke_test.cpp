#include <cstdint>
#include <cstdio>
#include <utility>

static_assert(__cplusplus >= 202302L, "TinyInfer requires C++23 or newer.");

namespace {

enum class SmokeStatus : std::uint8_t {
    Ok = 0,
    Failed = 1,
};

constexpr bool is_consteval_branch() noexcept {
    if consteval {
        return true;
    }
    return false;
}

}  // namespace

int main() {
    static_assert(is_consteval_branch(), "if consteval must evaluate true at compile time.");
    static_assert(std::to_underlying(SmokeStatus::Ok) == 0U);

    if (is_consteval_branch()) {
        std::puts("FAIL: expected runtime branch");
        return std::to_underlying(SmokeStatus::Failed);
    }

    std::puts("TinyInfer smoke test passed (C++23 toolchain OK).");
    return std::to_underlying(SmokeStatus::Ok);
}
