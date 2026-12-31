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

