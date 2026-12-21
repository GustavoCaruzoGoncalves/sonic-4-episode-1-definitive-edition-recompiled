#!/usr/bin/env bash
# run-linux.sh -- Launch Sonic 4 Episode I Recompiled directly on Linux
#
# Usage:
#   ./scripts/run-linux.sh [OPTIONS]
#
# Options:
#   --backend vulkan|opengl       Graphics backend (default: vulkan)
#   --resolution WxH              Target window/render resolution (default: 1920x1080)
#   --fullscreen                  Borderless fullscreen mode
#   --vsync fifo|mailbox|immediate Present mode (default: fifo)
#   --exec PATH                   Path to ps3-native AOT binary
#   --prepared-dir DIR            Path to Prepared game directory (contains self/EU_Retail.ELF & state/)
#   --mangohud                    Enable MangoHud overlay
#   --mangohud-output CSV_PATH    Enable MangoHud CSV benchmark logging to directory/file
#   --framelog PATH               Write runtime frame-timing log to PATH
#   --fps-log                     Enable runtime FPS telemetry on stderr
#   --help                        Show this help message

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

BACKEND="${PS3RECOMP_GRAPHICS_BACKEND:-vulkan}"
RESOLUTION="1920x1080"
FULLSCREEN="0"
PRESENT_MODE="${RSX_VK_PRESENT_MODE:-fifo}"
EXEC_PATH="${PS3_NATIVE_EXEC:-}"
PREPARED_DIR="${PS3_NATIVE_PREPARED_DIR:-}"
ENABLE_MANGOHUD=false
MANGOHUD_CSV=""
FRAMELOG_PATH=""
FPS_LOG="0"

usage() {
    sed -n '2,19p' "${BASH_SOURCE[0]}" | sed 's/^# \?//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --backend)         BACKEND="$2"; shift 2 ;;
        --resolution)      RESOLUTION="$2"; shift 2 ;;
        --fullscreen)      FULLSCREEN="1"; shift ;;
        --vsync)           PRESENT_MODE="$2"; shift 2 ;;
        --exec)            EXEC_PATH="$2"; shift 2 ;;
        --prepared-dir|--game-dir) PREPARED_DIR="$2"; shift 2 ;;
        --mangohud)        ENABLE_MANGOHUD=true; shift ;;
        --mangohud-output) ENABLE_MANGOHUD=true; MANGOHUD_CSV="$2"; shift 2 ;;
        --framelog)        FRAMELOG_PATH="$2"; shift 2 ;;
        --fps-log)         FPS_LOG="1"; shift ;;
        -h|--help)         usage; exit 0 ;;
        *) echo "ERROR: Unknown option: $1" >&2; usage >&2; exit 1 ;;
    esac
done

case "$BACKEND" in
    vulkan|opengl) ;;
    *) echo "ERROR: Unsupported --backend '$BACKEND' (expected 'vulkan' or 'opengl')" >&2; exit 1 ;;
esac

WIDTH="${RESOLUTION%x*}"
HEIGHT="${RESOLUTION#*x}"
if [[ ! "$WIDTH" =~ ^[0-9]+$ || ! "$HEIGHT" =~ ^[0-9]+$ ]]; then
    echo "ERROR: Invalid --resolution '$RESOLUTION' (expected WIDTHxHEIGHT, e.g. 1920x1080)" >&2
    exit 1
fi

if [[ -z "$EXEC_PATH" ]]; then
    if [[ -x "$REPO_DIR/build/linux-runtime-aot/ps3-native" ]]; then
        EXEC_PATH="$REPO_DIR/build/linux-runtime-aot/ps3-native"
    elif [[ -x "$REPO_DIR/launcher/target/release/Runtime/ps3-native" ]]; then
        EXEC_PATH="$REPO_DIR/launcher/target/release/Runtime/ps3-native"
    else
        echo "ERROR: ps3-native AOT binary not found. Build first with:" >&2
        echo "   ./scripts/build-linux.sh" >&2
        exit 1
    fi
fi

if [[ -z "$PREPARED_DIR" ]]; then
    DEFAULT_PREP="${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/Games/NPEB00153/Prepared"
    if [[ -d "$DEFAULT_PREP" ]]; then
        PREPARED_DIR="$DEFAULT_PREP"
    else
        echo "ERROR: Prepared game directory not found at $DEFAULT_PREP." >&2
        echo "       Import the game via Sonic4RecompLauncher or pass --prepared-dir DIR." >&2
        exit 1
    fi
fi

ELF_PATH="$PREPARED_DIR/self/EU_Retail.ELF"
STATE_DIR="$PREPARED_DIR/state"
VFS_ROOT="$PREPARED_DIR/runtime_disc_root"
HDD0_ROOT="$STATE_DIR/dev_hdd0"
HDD1_ROOT="$STATE_DIR/dev_hdd1"
GAMEDATA_ROOT="$STATE_DIR/gamedata"

if [[ ! -f "$ELF_PATH" ]]; then
    echo "ERROR: Prepared ELF not found: $ELF_PATH" >&2
    exit 1
fi
mkdir -p "$HDD0_ROOT" "$HDD1_ROOT" "$GAMEDATA_ROOT"

export PS3_VERBOSE="${PS3_VERBOSE:-0}"
export PS3_VFS_ROOT="$VFS_ROOT"
export PS3_HDD0_ROOT="$HDD0_ROOT"
export PS3_HDD1_ROOT="$HDD1_ROOT"
export PS3_GAMEDATA_ROOT="$GAMEDATA_ROOT"
export PS3_TITLE="Sonic the Hedgehog 4: Episode I"
export PS3_PRIO_START="1"
export PS3_VIDEO_RES="$( [[ "$HEIGHT" -ge 1080 ]] && echo "1080p" || echo "720p" )"

export PS3RECOMP_GRAPHICS_BACKEND="$BACKEND"
export PS3RECOMP_ENG_FEEDBACK_PER_PASS="1"
export PS3RECOMP_GCM_PPU_PUT_KICK="1"
export PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES="1"
export PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10="1"
export PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9="1"
export PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5="1"
export PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7="1"

export PS3RECOMP_VK_WINDOW="1"
export PS3RECOMP_VK_WIDTH="$WIDTH"
export PS3RECOMP_VK_HEIGHT="$HEIGHT"
export PS3RECOMP_VK_GUEST_PROGRAMS="1"
export PS3RECOMP_VK_DIRECT_PRESENT="${PS3RECOMP_VK_DIRECT_PRESENT:-1}"
export PS3RECOMP_VK_FPS="$FPS_LOG"
export VK_DRAW_BATCH="${VK_DRAW_BATCH:-1}"
export VK_DRAW_BATCH_FULL_BARRIER="${VK_DRAW_BATCH_FULL_BARRIER:-0}"
export RSX_VK_SYNC="${RSX_VK_SYNC:-0}"
export PS3RECOMP_VK_SHADER_MODE="${PS3RECOMP_VK_SHADER_MODE:-async}"
export PS3RECOMP_GL_SHADER_MODE="${PS3RECOMP_GL_SHADER_MODE:-${PS3RECOMP_VK_SHADER_MODE}}"
export PS3RECOMP_VK_SHADER_QUALITY="${PS3RECOMP_VK_SHADER_QUALITY:-auto}"
export PS3RECOMP_VK_MSAA="${PS3RECOMP_VK_MSAA:-0}"
export PS3RECOMP_VK_ANISO="${PS3RECOMP_VK_ANISO:-auto}"
export PS3RECOMP_RSX_WCB="${PS3RECOMP_RSX_WCB:-0}"
export PS3RECOMP_RSX_WDB="${PS3RECOMP_RSX_WDB:-0}"
export PS3RECOMP_RSX_RCB="${PS3RECOMP_RSX_RCB:-0}"
export PS3RECOMP_RSX_RDB="${PS3RECOMP_RSX_RDB:-0}"
export PS3RECOMP_RSX_STRICT="${PS3RECOMP_RSX_STRICT:-0}"
export PS3RECOMP_RSX_MT="${PS3RECOMP_RSX_MT:-0}"

SHADER_CACHE_DIR="${PS3RECOMP_SHADER_CACHE_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/ShaderCache}"
mkdir -p "$SHADER_CACHE_DIR"
export PS3RECOMP_VK_PIPELINE_CACHE="${PS3RECOMP_VK_PIPELINE_CACHE:-$SHADER_CACHE_DIR/ps3recomp_pipeline.cache}"

export PS3RECOMP_GL_WINDOW="1"
export PS3RECOMP_GL_WIDTH="$WIDTH"
export PS3RECOMP_GL_HEIGHT="$HEIGHT"
export PS3RECOMP_GL_GUEST_PROGRAMS="1"
export PS3RECOMP_GL_FPS="$FPS_LOG"
export PS3RECOMP_GL_MSAA="${PS3RECOMP_GL_MSAA:-$PS3RECOMP_VK_MSAA}"

# Runtime EDAT reader uses the application-generated INI, never a user .keys file.
RUNTIME_INI="${PS3RECOMP_KEYS_FILE:-}"
if [[ -z "$RUNTIME_INI" ]]; then
    CANDIDATE="${XDG_DATA_HOME:-$HOME/.local/share}/Sonic4Recomp/Cache/platform_runtime.ini"
    if [[ -f "$CANDIDATE" ]]; then
        RUNTIME_INI="$CANDIDATE"
    fi
fi
if [[ -n "$RUNTIME_INI" && -f "$RUNTIME_INI" ]]; then
    export PS3RECOMP_KEYS_FILE="$RUNTIME_INI"
fi

export PS3RECOMP_FULLSCREEN="$FULLSCREEN"
export PS3RECOMP_VK_FULLSCREEN="$FULLSCREEN"
export RSX_VK_PRESENT_MODE="$PRESENT_MODE"
export PS3RECOMP_OVERLAY="${PS3RECOMP_OVERLAY:-0}"

if [[ -n "$FRAMELOG_PATH" ]]; then
    if [[ "$FRAMELOG_PATH" != /* ]]; then
        FRAMELOG_PATH="$(pwd)/$FRAMELOG_PATH"
    fi
    mkdir -p "$(dirname "$FRAMELOG_PATH")"
    export PS3_FRAMELOG="$FRAMELOG_PATH"
fi

# Prefer X11 SDL video driver when DISPLAY is active (required by current VK_KHR_xlib_surface swapchain)
if [[ -n "${DISPLAY:-}" && -z "${SDL_VIDEODRIVER:-}" ]]; then
    export SDL_VIDEODRIVER="x11"
fi

if [[ "$ENABLE_MANGOHUD" == true ]]; then
    export MANGOHUD=1
    if [[ -n "$MANGOHUD_CSV" ]]; then
        MANGOHUD_DIR="$MANGOHUD_CSV"
        if [[ "$MANGOHUD_CSV" == *.csv ]]; then
            MANGOHUD_DIR="$(dirname "$MANGOHUD_CSV")"
        fi
        mkdir -p "$MANGOHUD_DIR"
        export MANGOHUD_CONFIG="output_folder=$MANGOHUD_DIR,autostart_log=1,log_interval=100,fps,frametime,cpu_stats,gpu_stats,vram,ram"
    fi
fi

echo "=== Sonic 4 Episode I Recompiled ==="
echo "   Executable: $EXEC_PATH"
echo "   ELF:        $ELF_PATH"
echo "   Backend:    $BACKEND (${WIDTH}x${HEIGHT}, vsync=$PRESENT_MODE, fullscreen=$FULLSCREEN)"
echo "   MangoHud:   $ENABLE_MANGOHUD"
echo ""

cd "$STATE_DIR"
if [[ "$ENABLE_MANGOHUD" == true ]] && command -v mangohud >/dev/null 2>&1; then
    if [[ "$BACKEND" == "opengl" ]]; then
        export MANGOHUD_DLSYM="${MANGOHUD_DLSYM:-1}"
        exec mangohud --dlsym "$EXEC_PATH" "$ELF_PATH"
    fi
    exec mangohud "$EXEC_PATH" "$ELF_PATH"
else
    exec "$EXEC_PATH" "$ELF_PATH"
fi
