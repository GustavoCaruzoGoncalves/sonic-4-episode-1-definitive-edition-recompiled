# Building Sonic 4 Recomp

Everything builds from this repository plus **your own** decrypted game executable.
The runtimes contain code recompiled from the game, so they cannot be built without
it; nothing from the game is stored here. All paths below are examples.

## What you need from the game

The decrypted `EBOOT.elf` of Sonic the Hedgehog 4: Episode I, EU, version 01.00
(`NPEB00153`), SHA-256
`d212badebbeb2eb0ea0f08604fb44a7c7fb1953d69f7a4b58879cec54e7221ce`.
Produce it from your PKG and `.rap` with the preparation CLI
([docs/KEYS.md](docs/KEYS.md)). The CLI loads platform constants from RPCS3's
public `key_vault` sources; it does not take a keys file:

```powershell
cd prep
cargo run --release --bin sonic4-prep -- eboot --pkg D:\game\Sonic4.pkg `
    --rap D:\game\EP0177-NPEB00153_00-SONICDL000000000.rap `
    --out D:\work\EBOOT.elf
```

Keep `EBOOT.elf` outside the repository (`build/` is ignored, but it is better
not to put game files in the tree at all).

## Toolchain

| Tool | Tested version | Used for |
|---|---|---|
| Rust (stable, MSVC host) | 1.99.1 | launcher, `prep`, Android `prepffi` |
| `rustup target add aarch64-linux-android` | | Android `prepffi` |
| Python | 3.13.15 (3.11+) | PPU/SPU AOT generation |
| LLVM / clang-cl, lld-link | 21.1.0 | Windows runtime |
| Visual Studio 2022 Build Tools (MSVC libraries + Windows SDK) | 17.x | Windows runtime, launcher |
| CMake | 4.5.0-rc1 (3.25+) | runtimes, SDL2, glslang |
| Ninja | 1.13.2 | runtimes |
| Vulkan SDK | 1.4.341.1 | Windows runtime headers |
| glslang | 16.6.0 install (Windows); source `291d839` (Android) | runtime shader compiler |
| Android SDK + NDK | NDK 28.2.13676358, platform 35, build-tools 35 | APK |
| SDL2 source | 2.32.8 | Android |
| JDK | 21 (Temurin) | Gradle |
| Gradle | 8.11.1 (wrapper included) | APK |

## Windows runtime (`ps3-native-module.exe`)

```powershell
./runtime/windows/build_runtime.ps1 -Elf D:\work\EBOOT.elf
# or, with a folder that holds llvm\, cmake\, ninja.exe, vulkan-sdk\<ver>\, glslang-*-install\, python313\
./runtime/windows/build_runtime.ps1 -Elf D:\work\EBOOT.elf -Toolchain D:\toolchains
```

The script:

1. checks the ELF hash;
2. runs the PPU AOT (`ps3-native prepare`, then the recorded startup slice in
   `runtime/windows/sonic4/boot_selection.json`, which holds function addresses only);
3. extracts the CRI audio SPU image from the ELF and lifts it;
4. compares every generated source with `runtime/windows/sonic4/expected_hashes.json`
   (the tested Alpha build), so a different ELF or toolchain drift fails loudly;
5. configures CMake (Release, clang-cl, Vulkan RSX, `PS3RECOMP_ATRAC_LGPL=OFF`) and
   builds `build/win-runtime/out/ps3-native-module.exe`.

The runtime links the dynamic MSVC CRT. Players need the
[Visual C++ Redistributable 2015-2022 x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Windows launcher and portable package

```powershell
cd launcher
cargo test --release
cd ..
./launcher/packaging/package_windows.ps1            # uses build/win-runtime/out/ps3-native-module.exe
```

The packaging script builds the launcher (embedding the SHA-256 of the runtime it
bundles), assembles the portable Windows ZIP and runs `tools/security/scan_release.py`
on the folder and the ZIP. Linux packages are produced with `./scripts/package-linux.sh`.

For development you can point the launcher at any runtime with
`SONIC4_RUNTIME_EXE=<path>`.

## Android APK

```powershell
./android/build_android.ps1 -Elf D:\work\EBOOT.elf -AndroidSdk D:\Android\Sdk `
    -Sdl2Source D:\src\SDL2-2.32.8 -GlslangSource D:\src\glslang `
    -JavaHome "C:\Program Files\Eclipse Adoptium\jdk-21"
```

Steps: AOT (reuses `build_runtime.ps1 -AotOnly`; pass `-AotJson build\win-runtime\aot.json`
to reuse an earlier run), SDL2 and glslang for `arm64-v8a`, `libmain.so` from
`runtime/android/ps3-native`, `libsonic4prep.so` from `android/prepffi`, then
`gradlew assembleRelease`. Output: `build/dist/Sonic4Recomp_Android_ARM64_v<version>.apk`.

Signing: set `SONIC4_KEYSTORE`, `SONIC4_KEYSTORE_PASSWORD`, `SONIC4_KEY_ALIAS` and
`SONIC4_KEY_PASSWORD`. Without them the APK is unsigned (`-unsigned.apk`) and must be
signed with `apksigner` before installing. Never commit a keystore.

## Preparation library and CLI

```powershell
cd prep
cargo test --release
cargo run --release --bin sonic4-prep -- inspect --pkg <pkg>
cargo run --release --bin sonic4-prep -- prepare --zip <zip> --out <dir> [--android]
```

## Release checks

```powershell
python tools/security/scan_release.py --git .
python tools/security/scan_release.py --archive build/dist/*.zip build/dist/*.apk --deep
```

`scan_release.py` fails on game file types (PKG, RAP, CPK, ELF, SELF, EDAT, SFO,
AT3...), PS3 file signatures, keys files and on known key values (stored only as
SHA-256 hashes in `tools/security/known_key_hashes.txt`).
