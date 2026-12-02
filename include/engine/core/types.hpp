#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace engine {

inline constexpr std::size_t kMaxTensorRank = 4;

enum class DType : std::uint8_t {
    F32,
    F16,
    BF16,
    I8,
    U8,
};

[[nodiscard]] constexpr std::size_t dtype_size(DType dtype) noexcept {
    switch (dtype) {
        case DType::F32:  return 4;
        case DType::F16:  return 2;
        case DType::BF16: return 2;
        case DType::I8:   return 1;
        case DType::U8:   return 1;
    }
    return 0;
}

[[nodiscard]] constexpr std::string_view dtype_name(DType dtype) noexcept {
    switch (dtype) {
        case DType::F32:  return "F32";
        case DType::F16:  return "F16";
        case DType::BF16: return "BF16";
        case DType::I8:   return "I8";
        case DType::U8:   return "U8";
    }
    return "UNKNOWN";
}

[[nodiscard]] constexpr std::optional<DType> parse_dtype(std::string_view s) noexcept {
    if (s == "F32")  return DType::F32;
    if (s == "F16")  return DType::F16;
    if (s == "BF16") return DType::BF16;
    if (s == "I8")   return DType::I8;
    if (s == "U8")   return DType::U8;
    return std::nullopt;
}

enum class LoadError : std::uint8_t {
    OpenFailed,
    StatFailed,
    NotRegularFile,
    EmptyFile,
    MmapFailed,
    FileTooSmall,
    HeaderTooLarge,
    MalformedJson,
    UnsupportedDType,
    RankTooHigh,
    InvalidOffsets,
    SizeMismatch,
    ShapeOverflow,
    DuplicateTensor,
};

[[nodiscard]] constexpr std::string_view load_error_name(LoadError err) noexcept {
    switch (err) {
        case LoadError::OpenFailed:       return "OpenFailed";
        case LoadError::StatFailed:       return "StatFailed";
        case LoadError::NotRegularFile:   return "NotRegularFile";
        case LoadError::EmptyFile:        return "EmptyFile";
        case LoadError::MmapFailed:       return "MmapFailed";
        case LoadError::FileTooSmall:     return "FileTooSmall";
        case LoadError::HeaderTooLarge:   return "HeaderTooLarge";
        case LoadError::MalformedJson:    return "MalformedJson";
        case LoadError::UnsupportedDType: return "UnsupportedDType";
        case LoadError::RankTooHigh:      return "RankTooHigh";
        case LoadError::InvalidOffsets:   return "InvalidOffsets";
        case LoadError::SizeMismatch:     return "SizeMismatch";
        case LoadError::ShapeOverflow:    return "ShapeOverflow";
        case LoadError::DuplicateTensor:  return "DuplicateTensor";
    }
    return "UnknownError";
}

[[nodiscard]] constexpr std::optional<std::uint64_t> checked_numel(
    std::span<const std::uint64_t> dims) noexcept {
    std::uint64_t total = 1;
    for (const std::uint64_t d : dims) {
        if (d == 0) {
            return std::uint64_t{0};
        }
        if (total > std::numeric_limits<std::uint64_t>::max() / d) {
            return std::nullopt;
        }
        total *= d;
    }
    return total;
}


struct TensorView {
    std::string_view name{};
    DType dtype{DType::BF16};
    std::uint8_t ndim{0};
    std::array<std::uint64_t, kMaxTensorRank> shape{};
    std::span<const std::byte> data{};

    [[nodiscard]] constexpr std::span<const std::uint64_t> dims() const noexcept {
        const std::size_t rank = (ndim <= kMaxTensorRank)
                                     ? static_cast<std::size_t>(ndim)
                                     : kMaxTensorRank;
        return std::span<const std::uint64_t>{shape.data(), rank};
    }

    [[nodiscard]] constexpr std::optional<std::uint64_t> numel() const noexcept {
        if (ndim > kMaxTensorRank) {
            return std::nullopt;
        }
        return checked_numel(dims());
    }

    [[nodiscard]] constexpr std::size_t byte_size() const noexcept {
        return data.size();
    }
};

}  