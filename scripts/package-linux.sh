#!/usr/bin/env bash
# Build the Linux packages: portable tar.gz, AppImage, .deb and .rpm.
# User data is never packaged. Game files, RAP licences and keys are rejected.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
LAUNCHER_DIR="$REPO_DIR/launcher"
PACK_DIR="$REPO_DIR/packaging/linux"
OUT_DIR="${OUT_DIR:-$REPO_DIR/build/dist}"
RUNTIME_EXE="${RUNTIME_EXE:-$REPO_DIR/build/linux-runtime-aot/ps3-native}"
VERSION="$(sed -n 's/^version = "\([^"]*\)"/\1/p' "$LAUNCHER_DIR/Cargo.toml" | head -1)"
DEB_VERSION="${VERSION/-/\~}"
RPM_VERSION="${VERSION%%-*}"
RPM_RELEASE="${RPM_RELEASE:-1}"   # raise it to publish the same version again
[[ "$VERSION" == *-* ]] && RPM_RELEASE="0.${VERSION#*-}"

if [[ ! -x "$RUNTIME_EXE" ]]; then
    echo "ERROR: Linux runtime not found: $RUNTIME_EXE" >&2
    echo "Build it with ./scripts/build-linux.sh --with-launcher" >&2
    exit 1
fi
# A runtime built before the fixed simulation clock would run the game too fast.
if ! grep -aq "PS3RECOMP_FPS_LIMIT" "$RUNTIME_EXE"; then
    echo "ERROR: $RUNTIME_EXE predates runtime/common/frame_timing. Rebuild it with ./scripts/build-linux.sh --with-launcher" >&2
    exit 1
fi

# The online code must be in the runtime too: an older build would ship without rankings.
if ! grep -aq "SONIC4_ONLINE_LIB" "$RUNTIME_EXE"; then
    echo "ERROR: $RUNTIME_EXE predates runtime/common/online. Rebuild it first" >&2
    exit 1
fi
[[ -n "${SONIC4_ONLINE_API:-}" ]] || echo "WARNING: SONIC4_ONLINE_API is not set; this launcher will have no online server" >&2

need() {
    command -v "$1" >/dev/null 2>&1 || { echo "ERROR: required tool not found: $1" >&2; exit 1; }
}
need cargo
need tar
need dpkg-deb
need rpmbuild
need python3

echo "=== Building launcher $VERSION ==="
(
    cd "$LAUNCHER_DIR"
    cargo build --release --locked
)
LAUNCHER_BIN="$LAUNCHER_DIR/target/release/Sonic4RecompLauncher"
[[ -x "$LAUNCHER_BIN" ]] || { echo "ERROR: launcher binary missing" >&2; exit 1; }
# The online client the game loads: results and rankings. Without it the game plays offline.
cargo build --release --locked --manifest-path "$REPO_DIR/online-client/game-bridge/Cargo.toml" --target-dir "$REPO_DIR/build/online-bridge"
ONLINE_LIB="$REPO_DIR/build/online-bridge/release/libsonic4_online.so"
[[ -f "$ONLINE_LIB" ]] || { echo "ERROR: libsonic4_online.so missing" >&2; exit 1; }

stage_common() {
    local dest="$1"
    local kind="$2"
    rm -rf "$dest"
    mkdir -p "$dest/Runtime" "$dest/LICENSES"
    install -m 0755 "$LAUNCHER_BIN" "$dest/Sonic4RecompLauncher"
    install -m 0755 "$RUNTIME_EXE" "$dest/Runtime/ps3-native"
    install -m 0755 "$ONLINE_LIB" "$dest/Runtime/libsonic4_online.so"
    # Other editions, from scripts/build-linux.sh --region: REGIONS="NPUB30127 NPJB00035 NPHB00187" (docs/REGIONS.md).
    for id in ${REGIONS:-}; do
        install -m 0755 "$REPO_DIR/build/linux-runtime-$id/ps3-native" "$dest/Runtime/ps3-native-$id"
        python3 "$REPO_DIR/scripts/neutral_paths.py" --check "$dest/Runtime/ps3-native-$id"
    done
    python3 "$REPO_DIR/scripts/neutral_paths.py" "$dest/Sonic4RecompLauncher" "$dest/Runtime/libsonic4_online.so"
    python3 "$REPO_DIR/scripts/neutral_paths.py" --check "$dest/Runtime/ps3-native"   # known by its hash: never changed here
    install -m 0644 "$REPO_DIR/recomplauncher.json" "$dest/recomplauncher.json"
    install -m 0755 "$PACK_DIR/check-deps.sh" "$dest/check-deps.sh"
    cat > "$dest/version.json" <<EOF
{
  "schema": 1,
  "name": "Sonic4RecompLauncher",
  "version": "$VERSION",
  "platform": "linux-x86_64",
  "channel": "$([[ "$VERSION" == *-* ]] && echo prerelease || echo stable)"
}
EOF
    cat > "$dest/install-kind.json" <<EOF
{
  "kind": "$kind",
  "version": "$VERSION"
}
EOF
    cat > "$dest/README.txt" <<EOF
SONIC 4 RECOMPILED $VERSION — LINUX x86-64
================================================
Import only your own PKG + RAP (ZIP or two files). No .keys file is requested.
User data lives in \$XDG_DATA_HOME/Sonic4Recomp or ~/.local/share/Sonic4Recomp.
Updating or uninstalling the launcher does not delete saves, settings or the game library.

Required libraries: SDL2, Vulkan loader, OpenGL, SPIRV-Cross.
Run ./check-deps.sh if the game does not start.
EOF
    cp "$REPO_DIR/LICENSE" "$dest/LICENSES/LICENSE.txt"
    cp "$REPO_DIR/THIRD_PARTY_NOTICES.md" "$dest/LICENSES/THIRD_PARTY_NOTICES.md"
    cp "$REPO_DIR"/licenses/*.txt "$dest/LICENSES/"
    if [[ -f "$REPO_DIR/runtime/linux/ps3-native/LICENSE" ]]; then
        cp "$REPO_DIR/runtime/linux/ps3-native/LICENSE" "$dest/LICENSES/ps3-native.LICENSE.txt"
    fi
    if [[ -f "$REPO_DIR/runtime/linux/ps3-native/external/ps3recomp/LICENSE" ]]; then
        cp "$REPO_DIR/runtime/linux/ps3-native/external/ps3recomp/LICENSE" "$dest/LICENSES/ps3recomp.LICENSE.txt"
    fi
}

# Fedora has no SPIRV-Cross library: the packages meant for it bring their own, and their start script points to it.
SPIRV_LIB="${SPIRV_LIB:-$(ldd "$RUNTIME_EXE" | awk '/libspirv-cross-c-shared/ {print $3}')}"
[[ -f "$SPIRV_LIB" ]] || { echo "ERROR: libspirv-cross-c-shared.so.0 not found (set SPIRV_LIB)" >&2; exit 1; }
bundle_spirv() {
    install -d "$1/Runtime/lib"
    install -m 0644 "$SPIRV_LIB" "$1/Runtime/lib/libspirv-cross-c-shared.so.0"
}

mkdir -p "$OUT_DIR"
WORKDIR="$REPO_DIR/build/linux-pack"
rm -rf "$WORKDIR"
mkdir -p "$WORKDIR"

PORTABLE_NAME="Sonic4-Recompiled-Linux-x86_64-Portable-v${VERSION}"
stage_common "$WORKDIR/$PORTABLE_NAME" "linux-portable"
echo "=== Portable tar.gz ==="
tar -C "$WORKDIR" -czf "$OUT_DIR/${PORTABLE_NAME}.tar.gz" "$PORTABLE_NAME"

echo "=== AppImage ==="
APPDIR="$WORKDIR/Sonic4Recompiled.AppDir"
stage_common "$APPDIR/usr/bin" "linux-appimage"
bundle_spirv "$APPDIR/usr/bin"
install -m 0755 "$PACK_DIR/AppRun" "$APPDIR/AppRun"
install -m 0644 "$REPO_DIR/recomplauncher.json" "$APPDIR/recomplauncher.json"
python3 - "$APPDIR/recomplauncher.json" "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.AppImage" <<'PY'
import json, sys
path, appimage = sys.argv[1], sys.argv[2]
data = json.load(open(path, encoding="utf-8"))
for section in ("start", "prepare"):
    programs = data.get(section, {}).get("program", [])
    if appimage not in programs:
        programs.insert(1, appimage)
        data[section]["program"] = programs
json.dump(data, open(path, "w", encoding="utf-8"), indent=2)
open(path, "a", encoding="utf-8").write("\n")
PY
install -m 0644 "$PACK_DIR/sonic4-recompiled.desktop" "$APPDIR/sonic4-recompiled.desktop"
# AppImage desktop Exec must be the AppRun target name.
sed -i 's/^Exec=.*/Exec=Sonic4RecompLauncher/' "$APPDIR/sonic4-recompiled.desktop"
install -m 0644 "$PACK_DIR/sonic4-recompiled.png" "$APPDIR/sonic4-recompiled.png"
install -m 0644 "$PACK_DIR/sonic4-recompiled.png" "$APPDIR/.DirIcon"
APPIMAGE_TOOL="${APPIMAGE_TOOL:-$REPO_DIR/build/tools/appimagetool-x86_64.AppImage}"
if [[ ! -x "$APPIMAGE_TOOL" ]]; then
    mkdir -p "$(dirname "$APPIMAGE_TOOL")"
    echo "Downloading appimagetool..."
    curl -fsSL -o "$APPIMAGE_TOOL" \
        "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage"
    chmod +x "$APPIMAGE_TOOL"
fi
APPIMAGE_OUT="$OUT_DIR/Sonic4-Recompiled-Linux-x86_64-v${VERSION}.AppImage"
ARCH=x86_64 "$APPIMAGE_TOOL" --appimage-extract-and-run "$APPDIR" "$APPIMAGE_OUT"
chmod +x "$APPIMAGE_OUT"

install_tree() {
    local root="$1"
    local kind="$2"
    stage_common "$root/opt/sonic4-recompiled" "$kind"
    install -d "$root/usr/bin" "$root/usr/share/applications" \
        "$root/usr/share/icons/hicolor/256x256/apps" \
        "$root/usr/share/icons/hicolor/48x48/apps" \
        "$root/usr/share/doc/sonic4-recompiled"
    install -m 0755 "$PACK_DIR/sonic4-recompiled" "$root/usr/bin/sonic4-recompiled"
    install -m 0644 "$PACK_DIR/sonic4-recompiled.desktop" "$root/usr/share/applications/sonic4-recompiled.desktop"
    install -m 0644 "$PACK_DIR/sonic4-recompiled-256.png" "$root/usr/share/icons/hicolor/256x256/apps/sonic4-recompiled.png"
    install -m 0644 "$PACK_DIR/sonic4-recompiled-48.png" "$root/usr/share/icons/hicolor/48x48/apps/sonic4-recompiled.png"
    install -m 0644 "$root/opt/sonic4-recompiled/README.txt" "$root/usr/share/doc/sonic4-recompiled/README.txt"
}

echo "=== DEB ==="
DEB_ROOT="$WORKDIR/deb"
install_tree "$DEB_ROOT" "linux-deb"
install -d "$DEB_ROOT/DEBIAN"
cat > "$DEB_ROOT/DEBIAN/control" <<EOF
Package: sonic4-recompiled
Version: $DEB_VERSION
Section: games
Priority: optional
Architecture: amd64
Maintainer: Sonic 4 Recomp contributors
Depends: libsdl2-2.0-0, libvulkan1, libgl1, libopengl0, libspirv-cross-c-shared0, libstdc++6, libc6
Description: Sonic the Hedgehog 4 Episode I recompilation
 Unofficial fan-made native recompilation launcher and runtime.
 This package does not include game files, RAP licences or PS3 keys.
 User data is stored in the home directory and is preserved on upgrade/removal.
EOF
install -m 0755 "$PACK_DIR/deb-postinst" "$DEB_ROOT/DEBIAN/postinst"
install -m 0755 "$PACK_DIR/deb-postrm" "$DEB_ROOT/DEBIAN/postrm"
DEB_OUT="$OUT_DIR/Sonic4-Recompiled-Linux-x86_64-v${VERSION}.deb"
dpkg-deb --build --root-owner-group "$DEB_ROOT" "$DEB_OUT"

echo "=== RPM ==="
RPM_TOP="$WORKDIR/rpmbuild"
rm -rf "$RPM_TOP"
mkdir -p "$RPM_TOP"/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
RPM_ROOT="$WORKDIR/rpm-root"
install_tree "$RPM_ROOT" "linux-rpm"
bundle_spirv "$RPM_ROOT/opt/sonic4-recompiled"
cat > "$RPM_TOP/SPECS/sonic4-recompiled.spec" <<EOF
Name: sonic4-recompiled
Version: $RPM_VERSION
Release: $RPM_RELEASE
Summary: Sonic the Hedgehog 4 Episode I recompilation
License: MIT
BuildArch: x86_64
Requires: libSDL2-2.0.so.0()(64bit), libvulkan.so.1()(64bit), libGLX.so.0()(64bit), libOpenGL.so.0()(64bit), libasound.so.2()(64bit), libstdc++.so.6()(64bit)
AutoReqProv: no

%description
Unofficial fan-made native recompilation launcher and runtime.
This package does not include game files, RAP licences or PS3 keys.
User data is stored in the home directory and is preserved on upgrade/removal.

%install
mkdir -p %{buildroot}
cp -a $RPM_ROOT/. %{buildroot}/

%files
/opt/sonic4-recompiled
/usr/bin/sonic4-recompiled
/usr/share/applications/sonic4-recompiled.desktop
/usr/share/icons/hicolor/256x256/apps/sonic4-recompiled.png
/usr/share/icons/hicolor/48x48/apps/sonic4-recompiled.png
/usr/share/doc/sonic4-recompiled/README.txt

%post
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
if [ -x /opt/sonic4-recompiled/check-deps.sh ]; then
  /opt/sonic4-recompiled/check-deps.sh || true
fi

%postun
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
EOF
# Without the post-install step, which strips the runtime: the launcher knows it by its hash.
rpmbuild --define "_topdir $RPM_TOP" --define "_build_id_links none" --define "__os_install_post %{nil}" -bb "$RPM_TOP/SPECS/sonic4-recompiled.spec"
RPM_BUILT="$(find "$RPM_TOP/RPMS" -name '*.rpm' | head -1)"
RPM_OUT="$OUT_DIR/Sonic4-Recompiled-Linux-x86_64-v${VERSION}.rpm"
cp -f "$RPM_BUILT" "$RPM_OUT"

echo "=== Security scan ==="
python3 "$REPO_DIR/tools/security/scan_release.py" --tree "$WORKDIR/$PORTABLE_NAME"
python3 "$REPO_DIR/tools/security/scan_release.py" --deep --archive "$OUT_DIR/${PORTABLE_NAME}.tar.gz" || true

echo "=== SHA-256 ==="
(
    cd "$OUT_DIR"
    sha256sum \
        "${PORTABLE_NAME}.tar.gz" \
        "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.AppImage" \
        "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.deb" \
        "Sonic4-Recompiled-Linux-x86_64-v${VERSION}.rpm" \
        | tee SHA256SUMS-linux.txt
)

echo "Linux packages ready in $OUT_DIR"
ls -lh "$OUT_DIR"/Sonic4-Recompiled-Linux-*
