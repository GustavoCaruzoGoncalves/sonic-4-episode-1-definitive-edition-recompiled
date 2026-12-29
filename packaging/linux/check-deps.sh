#!/bin/sh
# Print missing runtime libraries with distribution-specific install hints.
set -eu

missing=0
check() {
    lib="$1"
    label="$2"
    if ldconfig -p 2>/dev/null | grep -q "$lib"; then
        echo "OK  $label ($lib)"
        return
    fi
    if find /usr/lib /lib /usr/lib64 /lib64 -name "$lib*" 2>/dev/null | grep -q .; then
        echo "OK  $label ($lib)"
        return
    fi
    echo "MISSING  $label ($lib)"
    missing=1
}

echo "Sonic 4 Recompiled — Linux dependency check"
check "libSDL2-2.0.so.0" "SDL2"
check "libvulkan.so.1" "Vulkan loader"
check "libOpenGL.so.0" "OpenGL"
check "libGLX.so.0" "GLX"
if [ -f "$(dirname "$0")/Runtime/lib/libspirv-cross-c-shared.so.0" ]; then
    echo "OK  SPIRV-Cross (in the package)"
else
    check "libspirv-cross-c-shared.so" "SPIRV-Cross"
fi
check "libasound.so.2" "ALSA"

if [ "$missing" -ne 0 ]; then
    echo
    echo "Install the missing libraries before launching the game:"
    echo "  Debian/Ubuntu/Mint: sudo apt install libsdl2-2.0-0 libvulkan1 libgl1 libopengl0 libspirv-cross-c-shared0 libasound2t64"
    echo "  Fedora:             sudo dnf install SDL2 vulkan-loader libglvnd-opengl mesa-libGL alsa-lib (SPIRV-Cross comes in the .rpm)"
    exit 1
fi
echo "All required libraries were found."
