# Track 1 Linux Platform Dependency Audit (`LINUX_AUDIT.md`)

**Date:** 2026-12-19
**Branch:** `linux-port` (`tracks/t1-recomp` + `external/psp-recomp`)
**Baseline:** `tracks/t1-recomp` upstream `master`, `external/psp-recomp` commit `2ead3e3`

## Executive Summary

The underlying runtime (`external/psp-recomp`) **already has a working POSIX/Linux port**
(exercised by its `Makefile` for macOS and Linux). Almost all Windows-only friction lives in
the top-level `tracks/t1-recomp` build/installer layer (`CMakeLists.txt`, `CMakePresets.json`,
`install.py`, and `.bat` launchers).

There are **no deep architectural Win32 blockers**:
- Guest memory uses plain `calloc()` (128 MiB arena covering `0x04000000`..`0x0BFFFFFF`), not `VirtualAlloc`.
- Cooperative guest thread switching already uses POSIX `ucontext.h` (`getcontext`/`makecontext`/`swapcontext`) on Linux x86_64 (and custom asm on Apple Silicon).
- Audio already has `src/rt/audio_sdl.c` (SDL3 audio stream, 44.1 kHz stereo, preserving `SrAudioMixerStats` counters).
- Graphics already has `src/rt/gpu_sdl3vk/` (SDL3 + Vulkan GE backend and presenter with SMAA) and `src/rt/gui_sdl.c`.
- Disc `disc0:` path lookup in `src/rt/iso.c` reads ISO9660 directly and is already case-insensitive (`name_eq`).
- No `long`/`unsigned long` LP64 bugs were found in the Python C code emitter (`tools/codegen.py`).

## Classification Key

- **(a) Reusable SDL3 / POSIX / macOS path** — already exists in `external/psp-recomp`, just wire into CMake on Linux.
- **(b) Win32-only (must port or provide Linux equivalent)** — needs a small Linux code path or CMake/script update.
- **(c) Windows-only feature (gate behind `if(WIN32)`)** — compile/link only on Windows; POSIX stub or omission on Linux.

## Dependency Matrix

| Dependency | Location(s) | Class | Status / Action |
|---|---|---|---|
| **XAudio2** | `src/rt/audio_xaudio2.cpp`, `CMakeLists.txt` (`xaudio2` lib) | (c) + (a) | Gate `audio_xaudio2.cpp` and `xaudio2` link behind `if(WIN32)`. Use existing `src/rt/audio_sdl.c` on non-Windows. |
| **GDI presenter / Win32 GUI** | `src/rt/gui.c`, `gdi32`, `user32`, `dinput8`, `dxguid`, `ole32`, `winmm` | (c) + (a) | Gate `gui.c` and Win32 system libs behind `if(WIN32)`. Use existing `src/rt/gui_sdl.c` when `MGA_ENABLE_VULKAN=ON`, and add a minimal `gui_stub.c` (no-window) for pure-software / `MGA_RUNTIME_ONLY` Linux builds. |
| **D3D12 backend** | `src/rt/gpu_d3d12/*`, `d3d12`, `dxgi`, `CMakeLists.txt` | (c) | Default `MGA_ENABLE_D3D12` to `OFF` on non-Windows; gate sources, compile defs, tests, and libs behind `if(WIN32 AND MGA_ENABLE_D3D12)`. |
| **SDL3 + Vulkan renderer** | `src/rt/gpu_sdl3vk/*`, `src/rt/texture_scaler.cpp`, `third_party/xbrz/xbrz.cpp` | (a) | Remove the `if(NOT WIN32) message(FATAL_ERROR ...)` guard in `CMakeLists.txt`. Define `SR_SDL3VK` and `SR_SDL3VK_SMAA` (matching `Makefile`). |
| **SDL3 packaging & version** | `CMakeLists.txt` (`3.2.20-VC.zip`), `install.py` (`3.4.20-VC.zip`) | (b) | Upstream `CMakeLists.txt` pins stale `3.2.20` while `install.py` pins `3.4.20`. On Linux, use `find_package(SDL3 CONFIG QUIET)` with `FetchContent` source fallback pinned to `SDL3-3.4.20.tar.gz` (verified SHA-256). |
| **Win32 settings dialogs** | `src/rt/graphics_settings.c`, `src/rt/input_settings.c` | (c) + (a) | Gate behind `if(WIN32)`. Use existing `src/rt/settings_portable.c` on Linux. |
| **Media Foundation H.264** | `src/rt/h264_mf.c`, `src/rt/h264_psmf.c`, `mfplat`, `mfuuid`, `bcrypt` | (c) + (a) | Gate behind `if(WIN32)`. Use existing `src/rt/h264_stub.c` on Linux (FFmpeg VA-API/software decode is optional future work). |
| **Windows OSK** | `src/rt/osk_win.c` | (c) + (a) | Gate behind `if(WIN32)`. Use existing `src/rt/osk_posix.c` on Linux. |
| **`%LOCALAPPDATA%` / data paths** | `src/rt/platform.c`, `src/rt/settings_path.c` | (a) + (b) | `platform.c` already maps Linux to `$XDG_DATA_HOME/<app>` (fallback `~/.local/share/<app>`). Pass `SR_APPLICATION_DATA_NAME="mga-remaster"` in CMake on Linux. Update `settings_path.c` so Linux defaults to `sr_data_path()` when neither `SR_SETTINGS_DIR` nor `SR_DATA_DIR` is set (matching macOS). `SR_DATA_DIR` is already honored. |
| **`.bat` installers & launchers** | `Install Metal Gear Acid.bat`, `Launch Metal Gear Acid.bat` | (c) | Keep untouched for Windows users. Add Linux instructions / `--linux` support in `install.py`. |
| **`winget` / `vcvars64.bat` / VS Build Tools** | `install.py` | (b) | Add `--linux` (and non-`nt` auto-path) in `install.py`: skip `vcvars64.bat` / `clang-cl` / VC SDL3 zip; check `cmake`, `ninja`, `clang`/`gcc`, `glslangValidator`, Vulkan headers/loader, and SDL3 (optional if FetchContent enabled); print copy-pastable `apt install` line when missing. |
| **`llvm-lib.exe` / clang-cl flags** | `CMakeLists.txt` lines 102–110, `CMakePresets.json` | (c) + (b) | Already guarded by `if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")`. Keep for Windows. On GCC/Clang Linux, use `-Os` (GCC) or `-Oz` (Clang) with `-fno-strict-aliasing -fwrapv -ffp-contract=off`. |
| **Win32 threads / fibers / events** | `src/rt/sched.c`, `src/rt/platform.h`, `src/rt/platform.c`, `src/rt/log_file.c`, `src/rt/gpu_sdl3vk/ge_gpu.c` | (a) | `platform.h` maps `CreateFiberEx`/`SwitchToFiber`/`DeleteFiber`/`ConvertThreadToFiber` to `ucontext.h` (`sr_fiber_*`) on Linux. `log_file.c` has a full `pthread`/`poll` implementation. `ge_gpu.c` uses `SDL_CreateThread`. **Note:** `ucontext` is deprecated in POSIX.1-2008 though still fully supported in glibc on x86_64; works cleanly for both Clang and GCC. |
| **SEH / VEH / crash handler** | `src/rt/driver.c` (`SetUnhandledExceptionFilter`) | (c) + (b) | No `__try`/`__except` or `AddVectoredExceptionHandler` anywhere in runtime or generated C. `driver.c` installs a diagnostic `sr_crash_filter` on Windows only. Add an optional POSIX `sigaction(SIGSEGV, ...)` reporter in `driver.c` on Linux (skipped under ASan). |
| **`VirtualAlloc` / guest memory** | `src/rt/recomp.c` (`sr_mem_init`) | (a) | Uses standard `calloc(128 MiB, 1)` covering VRAM (`0x04000000`) + RAM (`0x08000000`). No `VirtualAlloc` or mirrored kernel mappings required by this runtime. |
| **`QueryPerformanceCounter` / timers** | `src/rt/platform.h`, `src/rt/platform.c`, `src/rt/sched.c`, `src/rt/hle.c` | (a) | `platform.h` maps `QueryPerformanceCounter`/`QueryPerformanceFrequency`/`Sleep`/`timeBeginPeriod` to `clock_gettime(CLOCK_MONOTONIC)` and `nanosleep()`. |
| **Win32 CRT / filesystem shims** | `src/rt/hle.c`, `src/rt/savedata.c`, `src/rt/settings_path.c` | (a) | `platform.h` maps `_findfirst`/`_findnext`/`_findclose` (via `glob`), `_stat64`, `_stricmp`, `_strnicmp`, `_unlink`, `_rmdir`, `_mkdir`. |
| **Path separators & case sensitivity** | `src/rt/iso.c`, `src/rt/hle.c`, `src/rt/settings_path.c`, `tools/mga/gen.py`, `tools/mga/extract.py` | (a) | `iso.c` walks ISO9660 directly with case-insensitive `name_eq()` (strips `;1`). `settings_path.c` accepts `/` and `\`. `tools/mga/gen.py` and `extract.py` use `pathlib.Path` (only help text messages mention backslashes). Note: host `ms0:`/`memstick/` lookups in `hle.c` rely on `glob` (case-sensitive on Linux); exact-case names match PPSSPP conventions. |
| **Windows sampler profiler** | `src/rt/perf_stats.c` (`SuspendThread`/`GetThreadContext`) | (c) | Already guarded by `#ifdef _WIN32`. No action needed. |
| **LP64 `long` / `unsigned long`** | `external/psp-recomp/tools/codegen.py`, `src/rt/` | (a) | Verified `codegen.py` emits fixed-width `<stdint.h>` types with zero `long`/`unsigned long` usage. Runtime uses `unsigned long` only for host counters (`g_oor_reads`, `s_cnt_*`, `g_mpeg_*`), `strtoul` parsing, and `ftell` file sizes — safe on LP64 x86_64. |
| **FPU DAZ/FTZ** | `src/rt/fpu_mode.c` | (a) | Uses `_mm_getcsr`/`_mm_setcsr` (`<xmmintrin.h>`) on `__x86_64__` — already works on Linux GCC/Clang. |
| **Hardcoded `.exe` / MSVC flags in tests** | `CMakeLists.txt`, `tools/tests/test_mga_install.py` | (b) | CMake test targets already branch on `CMAKE_C_SIMULATE_ID STREQUAL "MSVC"`. Linux runtime link flags need `-lm`, `-pthread`, `-ldl` as needed (and `CMAKE_DL_LIBS`). `test_mga_install.py` mocks Windows tool paths and stays passing on Linux when `--linux` is opt-in. |
| **SDL3 runtime DLL copy** | `CMakeLists.txt` lines 474–479 | (c)/(b) | Copying `$<TARGET_FILE:SDL3::SDL3-shared>` works on Linux too, and we should also set `BUILD_RPATH` to `$ORIGIN` on Linux so `mga` finds `libSDL3.so.0` when launched from the build dir. |

## Gaps Found Beyond Initial Checklist

1. **Pure-software / `MGA_RUNTIME_ONLY` Linux builds need `gui_stub.c`:** `gui_sdl.c` unconditionally includes `gpu_sdl3vk/ge_gpu.h` and `gpu_sdl3vk/sdl3vk.h`. When `MGA_ENABLE_VULKAN=OFF` on Linux, compiling `gui_sdl.c` fails unless a small no-window `gui_stub.c` is provided.
2. **CMake SDL3 version skew:** `CMakeLists.txt` references `3.2.20` (VC zip) while `install.py` references `3.4.20` (VC zip). Linux uses `3.4.20` source tarball to match `install.py` and the remaster plan.
3. **Missing `SR_SDL3VK_SMAA` define in CMake:** `external/psp-recomp/Makefile` passes `-DSR_SDL3VK_SMAA`; `CMakeLists.txt` only passed `SR_SDL3VK`.
4. **Missing `CMAKE_CXX_FLAGS` `-fno-exceptions -fno-rtti` consistency / `-pthread`/`-lm`:** Linux link line for `mga_driver` and CTest executables should explicitly link `Threads::Threads` and `m` (plus `dl` if needed).
5. **Headless mode (`--headless`) and `--warp`:** Not yet implemented in `driver.c` (follow-up tasks P1.1-T8 and P1.1-T11d for Gate G1). Note that `SR_NO_DIALOGS=1` and `SDL_VIDEODRIVER=dummy` exist on SDL3, though Vulkan requires a surface/ICD unless running pure software GE.
6. **`settings_path.c` default on Linux:** Previously fell back to `executable_directory` when `SR_DATA_DIR`/`SR_SETTINGS_DIR` were unset (unlike macOS which uses `sr_data_path()`).

## Gate G1 Readiness Assessment

No architectural blockers prevent Track 1 from compiling and running natively on Linux x86_64.
Remaining items after P1.1-T2..T7 for Gate G1:
- Headless CI flags (`--headless`, `--max-presents`, `--pad`, `--checkpoint-json`)
- Regression runner adapter (`tests/regression/runners/t1.py`)
- Verifying software checkpoint hash parity vs upstream `docs/reference/native_frontend_menu.json`
- Verifying Vulkan route to st00 / 30,000 presents on Linux GPU/ICD
- Full 44/44 stage smoke coverage (upstream `config/mga.toml` already defines 59 native modules)
