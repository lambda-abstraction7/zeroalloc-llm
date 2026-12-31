cmake_minimum_required(VERSION 3.25)

project(TinyInfer
    VERSION 0.1.0
    DESCRIPTION "Zero-allocation C++23 LLM inference engine"
    LANGUAGES CXX
)

# Enforce ISO C++23 without compiler extensions (-std=c++23, not -std=gnu++23).
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile_commands.json for clangd / clang-tidy.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Sanitizer toggles; ASan/UBSan and TSan are mutually exclusive.
option(TINYINFER_ENABLE_ASAN_UBSAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(TINYINFER_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

if(TINYINFER_ENABLE_ASAN_UBSAN AND TINYINFER_ENABLE_TSAN)
    message(FATAL_ERROR
        "ASan/UBSan and TSan cannot be enabled simultaneously. "
        "Use either Debug-ASanUBSan or Debug-TSan."
    )
endif()

# Interface target applying strict warnings only to TinyInfer's own targets.
add_library(tinyinfer_warnings INTERFACE)
target_compile_options(tinyinfer_warnings INTERFACE
    $<$<COMPILE_LANGUAGE:CXX>:-Wall>
    $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
    $<$<COMPILE_LANGUAGE:CXX>:-Werror>
    $<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>
    $<$<COMPILE_LANGUAGE:CXX>:-Wconversion>
)

# Interface target applying sanitizer compile and link flags together.
# Note: Apple clang does not support LeakSanitizer (LSan). ASan here checks
# memory errors and UB only; run macOS `leaks --atExit` on a non-sanitized
# build (e.g. RelWithDebInfo) to meet the Week 1 leak gate.
add_library(tinyinfer_sanitizers INTERFACE)
if(TINYINFER_ENABLE_ASAN_UBSAN)
    target_compile_options(tinyinfer_sanitizers INTERFACE
        $<$<COMPILE_LANGUAGE:CXX>:-fsanitize=address,undefined>
        $<$<COMPILE_LANGUAGE:CXX>:-fno-sanitize-recover=undefined>
        $<$<COMPILE_LANGUAGE:CXX>:-fno-omit-frame-pointer>
    )
    target_link_options(tinyinfer_sanitizers INTERFACE
        -fsanitize=address,undefined
    )
elseif(TINYINFER_ENABLE_TSAN)
    target_compile_options(tinyinfer_sanitizers INTERFACE
        $<$<COMPILE_LANGUAGE:CXX>:-fsanitize=thread>
        $<$<COMPILE_LANGUAGE:CXX>:-fno-omit-frame-pointer>
    )
    target_link_options(tinyinfer_sanitizers INTERFACE
        -fsanitize=thread
    )
endif()

# Core runtime library.
add_library(tinyinfer_core STATIC
    src/core/arena_allocator.cpp
)
target_include_directories(tinyinfer_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(tinyinfer_core PRIVATE
    tinyinfer_warnings
    tinyinfer_sanitizers
)

# Provides BUILD_TESTING (ON by default) and enables CTest when ON.
include(CTest)

if(BUILD_TESTING)
    add_executable(tinyinfer_smoke_test tests/smoke_test.cpp)
    target_include_directories(tinyinfer_smoke_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(tinyinfer_smoke_test PRIVATE
        tinyinfer_warnings
        tinyinfer_sanitizers
    )
    add_test(NAME smoke_test COMMAND tinyinfer_smoke_test)

    add_executable(tinyinfer_arena_allocator_test tests/arena_allocator_test.cpp)
    target_link_libraries(tinyinfer_arena_allocator_test PRIVATE
        tinyinfer_core
        tinyinfer_warnings
        tinyinfer_sanitizers
    )
    add_test(NAME arena_allocator_test COMMAND tinyinfer_arena_allocator_test)
endif()
