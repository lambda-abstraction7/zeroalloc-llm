cmake_minimum_required(VERSION 3.25)

project(zero_alloc_engine
    VERSION 0.1.0
    DESCRIPTION "Zero-allocation C++23 LLM inference engine (Day 1: safetensors + mmap)"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(WARNING "This project targets Clang (AppleClang or Homebrew LLVM). "
                    "Detected: ${CMAKE_CXX_COMPILER_ID}")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(ENGINE_WERROR "Treat warnings as errors" ON)
option(ENGINE_BUILD_TESTS "Build tests" ON)
option(ENGINE_BUILD_TOOLS "Build CLI tools (st_inspect)" ON)

set(ENGINE_SANITIZER "none" CACHE STRING
    "Sanitizer preset: none | asan (address+undefined) | tsan (thread)")
set_property(CACHE ENGINE_SANITIZER PROPERTY STRINGS none asan tsan)

if(ENGINE_SANITIZER STREQUAL "asan")
    set(_san_flags -fsanitize=address,undefined -fno-sanitize-recover=undefined)
    set(_debug_opt_flag -O1)
elseif(ENGINE_SANITIZER STREQUAL "tsan")
    set(_san_flags -fsanitize=thread)
    set(_debug_opt_flag -O1)
elseif(ENGINE_SANITIZER STREQUAL "none")
    set(_debug_opt_flag -O0)
else()
    message(FATAL_ERROR "ENGINE_SANITIZER must be none, asan, or tsan "
                        "(got '${ENGINE_SANITIZER}')")
endif()

add_library(engine_options INTERFACE)

set(_cxx_flags
    -Wall -Wextra -Wpedantic
    -Wshadow
    -Wconversion -Wsign-conversion
    -Wold-style-cast
    -Wcast-align
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wnull-dereference
    -Wdouble-promotion
    -Wformat=2
    -Wimplicit-fallthrough
    -fno-exceptions
    -fno-rtti
    -fno-omit-frame-pointer
)

if(ENGINE_WERROR)
    list(APPEND _cxx_flags -Werror)
endif()

target_compile_options(engine_options INTERFACE
    "$<$<COMPILE_LANGUAGE:CXX>:${_cxx_flags}>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Debug>>:${_debug_opt_flag};-g>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:-O3;-g>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:RelWithDebInfo>>:-O2;-g>"
)

target_compile_definitions(engine_options INTERFACE
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Debug>>:_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release,RelWithDebInfo>>:_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE>"
    "$<$<CONFIG:Release,RelWithDebInfo>:NDEBUG>"
)

include(CheckCXXCompilerFlag)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    check_cxx_compiler_flag("-mcpu=native" HAS_MCPU_NATIVE)
    if(HAS_MCPU_NATIVE)
        target_compile_options(engine_options INTERFACE
            "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release,RelWithDebInfo>>:-mcpu=native>")
    endif()
endif()

if(DEFINED _san_flags)
    target_compile_options(engine_options INTERFACE
        "$<$<COMPILE_LANGUAGE:CXX>:${_san_flags}>")
    target_link_options(engine_options INTERFACE ${_san_flags})
endif()

add_library(engine_loader STATIC
    src/loader/mmap_file.cpp
    src/loader/safetensors.cpp
)
add_library(engine::loader ALIAS engine_loader)

target_include_directories(engine_loader PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_link_libraries(engine_loader PUBLIC engine_options)

if(ENGINE_BUILD_TOOLS)
    add_executable(st_inspect tools/st_inspect.cpp)
    target_link_libraries(st_inspect PRIVATE engine::loader)
endif()

if(ENGINE_BUILD_TESTS)
    enable_testing()
    add_executable(test_safetensors tests/test_safetensors.cpp)
    target_link_libraries(test_safetensors PRIVATE engine::loader)
    add_test(NAME safetensors
             COMMAND test_safetensors
             WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()

message(STATUS "Compiler      : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Build type    : ${CMAKE_BUILD_TYPE}")
message(STATUS "Sanitizer     : ${ENGINE_SANITIZER}")
message(STATUS "Werror        : ${ENGINE_WERROR}")