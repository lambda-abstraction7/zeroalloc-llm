# TinyInfer

Zero-allocation C++23 LLM inference engine targeting Apple M4 (and later RTX 4090 CUDA), with no ML framework dependencies.

## Build & test

Requires CMake ≥ 3.25, Ninja, and a C++23-capable Clang (Xcode Command Line Tools on macOS).

### Debug + ASan/UBSan

```bash
cmake --preset Debug-ASanUBSan
cmake --build --preset Debug-ASanUBSan
ctest --preset Debug-ASanUBSan
```

### Debug + TSan

```bash
cmake --preset Debug-TSan
cmake --build --preset Debug-TSan
ctest --preset Debug-TSan
```

### RelWithDebInfo

```bash
cmake --preset RelWithDebInfo
cmake --build --preset RelWithDebInfo
ctest --preset RelWithDebInfo
```

ASan/UBSan and TSan are mutually exclusive; configuring with both enabled fails with a `FATAL_ERROR`.

### Leak checking on macOS

Apple clang does not ship LeakSanitizer (LSan), so `Debug-ASanUBSan` checks memory safety and UB only—it does **not** perform leak detection. To satisfy the Week 1 leak gate on macOS, run the built binary under `leaks` on a non-sanitized build:

```bash
leaks --atExit -- ./build/RelWithDebInfo/tinyinfer_smoke_test
```

## Layout

```text
include/tinyinfer/        Public headers
src/core/                 Core runtime (arena, guards, loader, model)
src/backends/
  scalar/                 Portable scalar reference backend
  neon/                   ARM64 NEON backend
  metal/                  Apple Metal / MSL backend
  cuda/                   CUDA backend
tests/                    CTest unit tests (no third-party framework)
benchmarks/               Microbenchmarks and roofline harnesses
scripts/                  Verification and benchmark scripts
docs/                     Design notes and reference docs
legacy/                   Archived pre-restructure files (excluded from build)
```

## Week 1 progress

### Done — Day 1 (~3 hrs)
- Repository restructured (`legacy/` preserves previous `CMakeLists.txt` and `include/engine/core/types.hpp`, excluded from the build).
- `CMakeLists.txt` enforcing ISO C++23 (`CMAKE_CXX_EXTENSIONS OFF`) with strict warnings (`-Wall -Wextra -Werror -Wpedantic -Wconversion`) via the `tinyinfer_warnings` interface target.
- `CMakePresets.json` defining configure, build, and test presets for `Debug-ASanUBSan`, `Debug-TSan`, and `RelWithDebInfo`.
- CTest wired up with a standalone C++23 smoke test (`tests/smoke_test.cpp`).

### Remaining for Week 1 (~11 hrs)
- **`ArenaAllocator` (~4 hrs):** Single `posix_memalign` / `std::aligned_alloc` slab with O(1) `alloc<T>(count, alignment=64)`, `mark()`, and `reset(mark)`, avoiding strict-aliasing / implicit-object-lifetime UB (`std::start_lifetime_as_array` or placement-new).
- **Global heap-allocation trap (~4 hrs):** Global `operator new` / `operator new[]` / `operator delete` overrides gated by a `thread_local` counter/flag (`ScopedNoAllocGuard`) to abort or record telemetry on any heap allocation inside guarded scopes.
- **`TensorView` & Week 1 CTest suite (~3 hrs):** Non-owning descriptor up to 4D shapes, contiguous/strided views, `std::span` backing, and explicit `DType` (`FP32`, `FP16`, `BF16`, `Q8_0`, `Q4_0`), plus tests proving:
  - 64-byte alignment across 10,000 random-sized arena allocations,
  - `ScopedNoAllocGuard` deterministically traps `std::vector::push_back` growth,
  - zero leaks via macOS `leaks --atExit` on a non-sanitized build alongside clean ASan/UBSan and TSan runs.
