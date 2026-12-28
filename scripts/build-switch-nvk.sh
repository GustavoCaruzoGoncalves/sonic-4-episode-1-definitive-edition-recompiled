#!/usr/bin/env bash
# Build the NVK Vulkan driver for Switch (libvulkan.a and its parts) in a rootless
# Podman container. Source: danfromtico/mesa-switch, pinned below. Nothing outside
# build/switch/nvk and Podman's own storage is written.
set -euo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
commit=d952058c
image=sonic4-nvk-build
work="$repo/build/switch/nvk"
src="$work/mesa"
mkdir -p "$work"
[[ -d "$src/.git" ]] || git clone https://github.com/danfromtico/mesa-switch "$src"
[[ "$(git -C "$src" rev-parse --short=8 HEAD)" == "$commit" ]] || git -C "$src" checkout -q "$commit"
podman build -t "$image" -f "$repo/runtime/switch/nvk/Containerfile" "$repo/runtime/switch/nvk"
# The project's own recipe, with podman in place of docker.
sed -e 's/\bdocker\b/podman/g' -e "s/^IMAGE_NAME=.*/IMAGE_NAME=$image/" -e 's/^CONTAINER_NAME=.*/CONTAINER_NAME=sonic4-nvk/' \
    "$src/build-switch.sh" > "$work/build.sh"
(cd "$src" && bash "$work/build.sh")
# The recipe builds with -O1. -O2 took 3% off the CPU time of the game's video thread.
podman start sonic4-nvk > /dev/null
podman exec sonic4-nvk bash -c 'export PATH="/usr/local/libexec:/project/builddir-native/src/compiler/clc:/project/builddir-native/src/compiler/spirv:$PATH"; cd /project && meson configure builddir-switch -Doptimization=2 && ninja -C builddir-switch src/nouveau/vulkan/libvulkan.a'
foreign="$(podman run --rm -v "$src:/project" "$image" sh -c 'cd $(mktemp -d) && ar x /project/builddir-switch/src/nouveau/vulkan/libvulkan.a && for f in *; do [ "$(od -An -tx1 -j18 -N1 "$f")" = " b7" ] || echo "$f"; done' | wc -l)"
[[ "$foreign" == 0 ]] || { echo "libvulkan.a has $foreign objects that are not AArch64" >&2; exit 1; }
{ echo "mesa-switch $(git -C "$src" rev-parse HEAD)"; echo "mesa $(cat "$src/VERSION")"
  echo "image $(podman image inspect "$image" --format '{{.Id}}')"
  podman run --rm "$image" sh -c 'cat /opt/devkitpro/libnx/include/switch/version.h 2>/dev/null; /opt/devkitpro/devkitA64/bin/aarch64-none-elf-gcc --version | head -1; dkp-pacman -Q libnx devkitA64; rustc --version; meson --version'
  (cd "$src/builddir-switch" && find . -name "lib*.a" -exec sha256sum {} + | sort -k2); } > "$work/BUILD_INFO.txt"
cat "$work/BUILD_INFO.txt" | head -12
