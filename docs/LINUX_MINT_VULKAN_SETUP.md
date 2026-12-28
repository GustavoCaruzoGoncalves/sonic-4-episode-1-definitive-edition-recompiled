# Linux Mint + Vulkan Setup for Sonic 4 Episode I Recompiled

This document describes the Linux environment configuration for building and running Sonic 4 Episode I Recompiled natively on Linux Mint 22.3 Zena with an NVIDIA RTX 5060 GPU via Vulkan.

## 1. System Configuration

| Component | Details |
|-----------|---------|
| System | Linux Mint 22.3 Zena |
| Base | Ubuntu 24.04 Noble |
| Architecture | x86_64 |
| Kernel | 6.14.0-37-generic (or newer) |
| Filesystem | ext4 |
| Display server | X11 (Xorg) |

## 2. Hardware Detection

| Component | Details |
|-----------|---------|
| CPU | AMD Ryzen 7 5700X (8 cores / 16 threads) |
| GPU | NVIDIA GeForce RTX 5060 |
| VRAM | 8 GB GDDR6 |
| RAM | 31 GiB |

## 3. NVIDIA Driver

| Item | Value |
|------|-------|
| Driver | 620.73.04 (proprietary) |
| Kernel module | nvidia |
| OpenGL | NVIDIA 620.73.04 |
| Vulkan ICD | nvidia_icd.json |

The NVIDIA proprietary driver provides full Vulkan 1.3 support with the following extensions:
- `VK_KHR_surface`
- `VK_KHR_swapchain`
- `VK_KHR_dynamic_rendering`
- `VK_EXT_descriptor_indexing`
- `VK_KHR_buffer_device_address`
- And many more

## 4. Vulkan Environment

### 4.1 Vulkan API Version

- **Supported version**: Vulkan 1.3.275 (VK_API_VERSION_1_3)
- **Actual ICD version**: 1.4.357 (NVIDIA driver internal version)

### 4.2 Vulkan ICD

The active ICD is the NVIDIA proprietary driver:

```
/usr/share/vulkan/icd.d/nvidia_icd.json
```

The ICD uses `libGLX_nvidia.so.0` for the GLX surface extension. This is the correct driver for the RTX 5060.

### 4.3 Vulkan Components Installed

| Component | Package | Version |
|-----------|---------|---------|
| Vulkan Loader | libvulkan1 | 1.3.275 |
| Vulkan Headers | libvulkan-dev | 1.3.275 |
| Vulkan Tools | vulkan-tools | 1.3.275 |
| Validation Layers | vulkan-validationlayers | 1.3.275 |
| SPIR-V Tools | spirv-tools | available |
| glslangValidator | glslang-tools | available |

### 4.4 Verification

Run these commands to verify Vulkan is working:

```bash
# Verify ICD loading
vulkaninfo --summary | head -30

# Test Vulkan rendering
vkcube

# Check available extensions
vulkaninfo --summary | grep "VK_EXT"
```

Expected `vulkaninfo` output should show:
- GPU: NVIDIA GeForce RTX 5060
- Driver: NVIDIA proprietary
- API version: 1.3.x

## 5. Toolchain

| Tool | Required | Installed | Version |
|------|----------|-----------|---------|
| GCC | Yes | Yes | 13.3.0 |
| G++ | Yes | Yes | 13.3.0 |
| Clang | Yes | Yes | 18.1.3 |
| LLVM | Yes | Yes | 18.1.3 |
| CMake | Yes | Yes | 3.28.3 |
| Ninja | Yes | Yes | 1.11.1 |
| Make | Yes | Yes | 4.3 |
| pkg-config | Yes | Yes | 0.29.2 |
| Git | Yes | Yes | 2.43.0 |
| Python 3 | Yes | Yes | 3.12.3 |
| SDL2 | Yes | Yes | 2.30.0 |

### Notes on Toolchain

- **Clang 18** is used as the primary compiler (matching the project's Windows configuration).
- GCC 13 is available as fallback.
- Ninja is used as the build generator for fast parallel builds.
- Python 3.11+ is required (3.12 on this system).

## 6. Project Dependencies

### 6.1 External Dependencies

| Dependency | Source | Status |
|------------|--------|--------|
| ps3recomp | Git submodule | Vendorized at `external/ps3recomp/` |
| SPIRV-Cross | System (spirv-tools) | Available via `/usr/include/spirv_cross/` |
| Vulkan Headers | System (libvulkan-dev) | Available via `/usr/include/vulkan/` |
| SDL2 | System (libsdl2-dev) | Available via `/usr/include/SDL2/` |
| nlohmann/json | Bundled stub | Minimal implementation at `src/nlohmann/json.hpp` |

### 6.2 ps3recomp Submodule

The ps3recomp submodule is vendorized (no `.git` directory). Its pin is recorded in `deps.lock.json`.

The build system verifies the submodule revision matches `deps.lock.json` during configuration.

To update the submodule:
```bash
git submodule update --init --recursive
```

## 7. Project Structure

```
sonic4-recomp/
├── CMakeLists.txt                 # Top-level CMake config
├── CMakePresets.json              # Build presets
├── runtime/
│   ├── linux/
│   │   └── ps3-native/           # ★ Linux runtime (NEW)
│   │       ├── CMakeLists.txt    # Linux build configuration
│   │       ├── src/
│   │       │   ├── launcher.cpp
│   │       │   ├── launcher_config.h.in
│   │       │   ├── native_*.cpp  # Linux-native implementations
│   │       │   └── nlohmann/     # Minimal JSON stub
│   │       └── AGENTS.md
│   ├── windows/
│   │   └── ps3-native/           # Windows runtime (unchanged)
│   └── android/
│       └── ps3-native/           # Android runtime (unchanged)
├── external/
│   └── ps3recomp/                 # ps3recomp submodule
├── scripts/
│   ├── build-linux.sh            # ★ Linux build script
│   └── run-linux.sh              # ★ Linux run script
├── sonic4/                        # Game data and AOT configs
│   ├── boot_selection.json
│   └── expected_hashes.json
└── docs/
    └── LINUX_MINT_VULKAN_SETUP.md  # This document
```

## 8. Build Configuration

### 8.1 CMake Options

| Option | Default | Description |
|--------|---------|-------------|
| `CMAKE_BUILD_TYPE` | Release | Debug or Release |
| `CMAKE_C_COMPILER` | clang | C compiler (clang recommended) |
| `CMAKE_CXX_COMPILER` | clang++ | C++ compiler (clang++ recommended) |
| `PS3RECOMP_RSX_VULKAN` | ON | Enable Vulkan RSX backend |
| `PS3RECOMP_RSX_OPENGL` | ON | Enable OpenGL fallback backend |
| `PS3RECOMP_ATRAC_LGPL` | OFF | Stub cellAtrac (avoids LGPL) |
| `PS3RECOMP_FIBER_BACKEND` | ucontext | Fiber backend (ucontext) |
| `PS3RECOMP_BUILD_TESTS` | OFF | Build unit tests |
| `PS3_NATIVE_RECOMP_DIR` | "" | PPU AOT directory (optional) |
| `PS3_NATIVE_SPU_DIR` | "" | SPU AOT directory (optional) |

### 8.2 Build Types

**Debug**:
```bash
./scripts/build-linux.sh --config Debug
```

**Release**:
```bash
./scripts/build-linux.sh --config Release
```

**Full build with game**:
```bash
./scripts/build-linux.sh --elf /path/to/EBOOT.elf --config Release --jobs 16
```

### 8.3 Build Script Usage

The `build-linux.sh` script handles the complete build process:

```bash
# Build runtime library only (no game ELF needed)
./scripts/build-linux.sh

# Build runtime library with Debug configuration
CONFIG=Debug ./scripts/build-linux.sh

# Full build with AOT generation (requires EBOOT.elf)
./scripts/build-linux.sh --elf /path/to/EBOOT.elf --jobs 16

# Custom build directory
./scripts/build-linux.sh --build-dir /tmp/my-build
```

## 9. Build Process

The build has two phases:

### Phase 1: Runtime Library (always)

Compiles the ps3recomp runtime and native Linux glue code into a static library.

```bash
cd build/linux-runtime
ninja ps3recomp_runtime
```

Output: `build/linux-runtime/external/ps3recomp/libps3recomp_runtime.a`

### Phase 2: Full Executable (requires game EBOOT.elf)

1. **PPU AOT**: The Python CLI lifts the game ELF and compiles selected functions.
2. **SPU AOT**: The CRI audio SPU image is extracted and lifted.
3. **Native Build**: CMake links the runtime library with AOT-generated code.

## 10. Running the Game

```bash
# Basic run with Vulkan
./scripts/run-linux.sh

# Run with OpenGL fallback
./scripts/run-linux.sh --backend opengl

# Run with custom game directory
./scripts/run-linux.sh --game-dir /path/to/sonic4/data

# Enable Vulkan validation layers
VK_LAYER_PATH=/usr/share/vulkan/explicit_layer.d ./scripts/run-linux.sh

# Multi-GPU system: force NVIDIA
export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/nvidia_icd.json
./scripts/run-linux.sh
```

## 11. Platform-Specific Adaptations

### 11.1 Source Files

| File | Purpose | Platform Notes |
|------|---------|----------------|
| `native_scheduler.cpp` | Thread scheduling | Uses pthreads + semaphores; `std::max` from `<algorithm>` |
| `native_system_manager.cpp` | System calls | `clock_gettime` with `_POSIX_C_SOURCE=200809L`; `/dev/urandom` |
| `native_input.cpp` | Controller input | SDL2 gamepad mapping; PS3 cellPad error codes stubbed |
| `native_gpu_memory.cpp` | RSX memory | Vulkan device memory; PS3 cellGcm error codes stubbed |
| `native_config.cpp` | Game config | Minimal JSON parser stub (nlohmann/json.hpp) |
| `native_rsxaudio.cpp` | Audio output | SDL2 audio callback; PS3 cellAudio error codes stubbed |
| `native_storage.cpp` | Save data | POSIX file I/O |
| `native_stop.cpp` | Signal handling | POSIX signals |
| `native_usb.cpp` | USB emulation | Stub (not needed for Sonic 4) |
| `launcher.cpp` | Entry point | POSIX exec; `RSX_BACKEND_NAME` from config header |

### 11.2 Key Differences from Windows

| Aspect | Windows | Linux |
|--------|---------|-------|
| Compiler | clang-cl | clang++ |
| Threads | Win32 threads | pthreads |
| Surface | Win32 window + WGL | SDL2 window + GLX |
| Time | GetSystemTimeAsFileTime | clock_gettime(CLOCK_REALTIME) |
| Random | BCryptGenRandom | /dev/urandom |
| Audio | XAudio2 | SDL2 audio |
| Input | XInput | SDL2 gamepad |
| Paths | `\\` separators, drive letters | `/` separators |
| Shader compilation | glslang + SPIRV-Cross DLL | glslang + SPIRV-Cross (system) |
| Dynamic loading | LoadLibrary/GetProcAddress | dlopen/dlsym |

### 11.3 Vulkan Surface Creation

The Vulkan surface is created via SDL2's `SDL_Vulkan_CreateSurface()`, which uses:
- `VK_EXT_glx_surface` on X11 systems
- `VK_KHR_wayland_surface` on Wayland systems (if SDL2 is built with Wayland support)

This is transparent to the ps3recomp renderer, which only needs a `VkSurfaceKHR` handle.

### 11.4 Fiber Backend

The project uses `ucontext`-based fibers on Linux. This is implemented in ps3recomp's runtime and provides compatible stack swapping for the recompiled PPU code.

## 12. Preserved Backends

The following backends are **preserved and unmodified**:

- **Vulkan on Windows** (D3D12-style RSX backend via Vulkan)
- **OpenGL traditional** (desktop OpenGL 3.3)
- ~~OpenGL ES (mobile)~~ — removed later; Android now uses only Vulkan
- **D3D12 on Windows**
- **Android builds** (unchanged)

The Linux build adds:
- Vulkan via NVIDIA ICD (primary)
- OpenGL fallback (via GLX)

## 13. Troubleshooting

### Vulkan not detected

```bash
# Check ICD
cat /usr/share/vulkan/icd.d/nvidia_icd.json
ls -la /usr/lib/x86_64-linux-gnu/libvulkan.so*

# Verify with vulkaninfo
vulkaninfo --summary 2>&1 | head -30
```

### Build fails at cmake configuration

```bash
# Check cmake version (needs 3.25+)
cmake --version

# Clean and reconfigure
rm -rf build/linux-runtime/CMakeCache.txt
./scripts/build-linux.sh
```

### Linker errors (vm_base, g_barrier_sync_watch)

These symbols are provided by AOT-generated code. They require the game EBOOT.elf:

```bash
./scripts/build-linux.sh --elf /path/to/EBOOT.elf
```

### SDL2 not found

```bash
sudo apt-get install libsdl2-dev
```

### glslangValidator not found

```bash
sudo apt-get install glslang-tools
```

### Validation layers not loading

```bash
# Set layer path
export VK_LAYER_PATH=/usr/share/vulkan/explicit_layer.d
vulkaninfo --validation
```

## 14. Known Limitations

1. **Game EBOOT.elf required**: The full executable build requires a decrypted EBOOT.elf from the PS3 game. This is not distributed with the repository.
2. **Fiber backend**: Uses `ucontext`, which is deprecated in POSIX. Alternative fiber backends may be needed on future systems.
3. **JSON parser**: The bundled nlohmann/json.hpp is a minimal stub. Only basic JSON operations are supported (flat objects, strings, integers).
4. **Audio timing**: Audio uses SDL2's callback-based system. Precise PS3 audio timing emulation is limited.
5. **Save data**: Uses flat files; PS3 virtual memory card format is not emulated.

## 15. Commands Reference

```bash
# Full build with game
CONFIG=Release JOBS=16 ./scripts/build-linux.sh --elf /path/to/EBOOT.elf

# Runtime-only build
./scripts/build-linux.sh

# Debug build
CONFIG=Debug ./scripts/build-linux.sh

# Run with Vulkan
./scripts/run-linux.sh --backend vulkan

# Run with OpenGL
./scripts/run-linux.sh --backend opengl

# Run with validation layers
VK_LAYER_PATH=/usr/share/vulkan/explicit_layer.d ./scripts/run-linux.sh

# Vulkan verification
vulkaninfo --summary
vkcube
glslangValidator --help

# CMake manual build
cd build/linux-runtime
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_RSX_OPENGL=ON \
    -DPS3RECOMP_VULKAN_INCLUDE_DIR=/usr/include \
    /path/to/sonic4-recomp/runtime/linux/ps3-native
ninja -j$(nproc) ps3recomp_runtime
```
