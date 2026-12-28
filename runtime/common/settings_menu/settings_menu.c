/* settings_menu.c -- see settings_menu.h */
#define _GNU_SOURCE
#include "settings_menu.h"
#include "settings_menu_font.inc"
#include "graphics_settings.h"
#include "frame_clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef SONIC4_ABILITIES
#include "abilities.h"
#endif

#include "stb_truetype.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define KEY_UP 0x26
#define KEY_DOWN 0x28
#define KEY_LEFT 0x25
#define KEY_RIGHT 0x27
#define KEY_CONFIRM 0x0D
#define KEY_CONFIRM2 0x5A
#define KEY_BACK 0x1B
#define KEY_BACK2 0x08
#define KEY_CATL 0x51
#define KEY_CATR 0x45
#else
#include <sys/stat.h>
#include <unistd.h>
#define KEY_UP 82
#define KEY_DOWN 81
#define KEY_LEFT 80
#define KEY_RIGHT 79
#define KEY_CONFIRM 40
#define KEY_CONFIRM2 29
#define KEY_BACK 41
#define KEY_BACK2 42
#define KEY_CATL 20
#define KEY_CATR 8
#endif

/* CELL_PAD_CTRL_* */
enum {
    PAD_SELECT = 1 << 0, PAD_L3 = 1 << 1, PAD_R3 = 1 << 2, PAD_START = 1 << 3,
    PAD_UP = 1 << 4, PAD_RIGHT = 1 << 5, PAD_DOWN = 1 << 6, PAD_LEFT = 1 << 7,
    PAD_L2 = 1 << 8, PAD_R2 = 1 << 9, PAD_L1 = 1 << 10, PAD_R1 = 1 << 11,
    PAD_TRI = 1 << 12, PAD_CIRCLE = 1 << 13, PAD_CROSS = 1 << 14, PAD_SQUARE = 1 << 15
};

enum { LIVE, RESTART, UNAVAIL };
enum { TOGGLE, CHOICE, RANGE };

typedef struct {
    const char *id, *pt, *en, *toml_table, *toml_key, *env, *live_key;
    int kind, apply, cat;
    int min, max, step;
    const char* const* labels;
    int nlabels;
} Opt;

enum { CAT_VIDEO, CAT_PERF, CAT_AUDIO, CAT_CTRL, CAT_UI, CAT_GAME, CAT_N };

static const char* const L_FILTER[] = { "Bilinear", "Nearest" };
static const char* const L_ANISO[] = { "Jogo", "2x", "4x", "8x", "16x" };
static const char* const L_PRESENT[] = { "FIFO (VSync)", "Mailbox", "Immediate" };
static const char* const L_FPS[] = { "30", "60", "90", "120", "Ilimitado" };
static const int V_FPS[] = { 30, 60, 90, 120, 0 };
static const char* const L_QUAL[] = { "Auto", "Baixa", "Alta", "Ultra" };
static const char* const L_MSAA[] = { "Off", "Auto", "2x", "4x", "8x" };
static const char* const L_ENTER[] = { "Cross", "Circle" };
static const char* const L_DROP[] = { "Não", "Quadrado", "X (homing: Quadrado)" };
static const char* const L_MUSIC[] = { "Tema especial", "Música da fase" };
static const char* const L_ONOFF[] = { "Não", "Sim" };
static const char* const L_BACK[] = { "Vulkan", "OpenGL" };
static const char* const L_DISP[] = { "Janela", "Tela cheia" };
static const char* const L_ASPECT[] = { "Auto", "16:9", "4:3", "Esticar" };
static const char* const L_PS3[] = { "Auto", "720p", "1080p" };
static const char* const L_SHMODE[] = { "Sync", "Async" };

static const Opt OPTS[] = {
    { "filter", "Filtro de escala", "Scale filter", "global_graphics", "output_filter", "PS3RECOMP_VK_OUTPUT_FILTER", "PS3RECOMP_VK_OUTPUT_FILTER", CHOICE, LIVE, CAT_VIDEO, 0, 1, 1, L_FILTER, 2 },
    { "aniso", "Anisotropia", "Anisotropy", "global_graphics", "anisotropic_filter", "PS3RECOMP_VK_ANISO", "PS3RECOMP_VK_ANISO", CHOICE, LIVE, CAT_VIDEO, 0, 4, 1, L_ANISO, 5 },
    { "present", "Modo de apresentação", "Present mode", "global_graphics", "present_mode", "RSX_VK_PRESENT_MODE", "RSX_VK_PRESENT_MODE", CHOICE, LIVE, CAT_VIDEO, 0, 2, 1, L_PRESENT, 3 },
    { "fps", "Limite de FPS", "Frame rate limit", "global_graphics", "fps_limit", "PS3RECOMP_FPS_LIMIT", "PS3RECOMP_FPS_LIMIT", CHOICE, LIVE, CAT_VIDEO, 0, 4, 1, L_FPS, 5 },
    { "wait", "Espera extra (ms)", "Extra frame wait (ms)", "global_graphics", "frame_wait_ms", "PS3_FRAME_WAIT", "PS3_FRAME_WAIT", RANGE, LIVE, CAT_VIDEO, 0, 100, 1, NULL, 0 },
    { "quality", "Qualidade de shader", "Shader quality", "global_graphics", "shader_quality", "PS3RECOMP_VK_SHADER_QUALITY", "PS3RECOMP_VK_SHADER_QUALITY", CHOICE, LIVE, CAT_VIDEO, 0, 3, 1, L_QUAL, 4 },
    { "msaa", "Anti-aliasing", "Anti-aliasing", "global_graphics", "anti_aliasing", "PS3RECOMP_VK_MSAA", NULL, CHOICE, RESTART, CAT_VIDEO, 0, 4, 1, L_MSAA, 5 },
    { "width", "Largura", "Width", "global_graphics", "width", "PS3RECOMP_VK_WIDTH", NULL, RANGE, RESTART, CAT_VIDEO, 640, 3840, 160, NULL, 0 },
    { "height", "Altura", "Height", "global_graphics", "height", "PS3RECOMP_VK_HEIGHT", NULL, RANGE, RESTART, CAT_VIDEO, 360, 2160, 90, NULL, 0 },
    { "backend", "Renderizador", "Renderer", "global_graphics", "backend", "PS3RECOMP_GRAPHICS_BACKEND", NULL, CHOICE, RESTART, CAT_VIDEO, 0, 1, 1, L_BACK, 2 },
    { "display", "Modo de tela", "Display mode", "global_graphics", "display_mode", "PS3RECOMP_FULLSCREEN", NULL, CHOICE, RESTART, CAT_VIDEO, 0, 1, 1, L_DISP, 2 },
    { "aspect", "Proporção", "Aspect ratio", "global_graphics", "aspect_ratio", "PS3RECOMP_ASPECT_RATIO", NULL, CHOICE, RESTART, CAT_VIDEO, 0, 3, 1, L_ASPECT, 4 },
    { "ps3res", "Resolução do PS3", "PS3 resolution", "global_graphics", "ps3_video_res", "PS3_VIDEO_RES", NULL, CHOICE, RESTART, CAT_VIDEO, 0, 2, 1, L_PS3, 3 },
    { "sync", "Sync estrito da GPU", "Strict GPU sync", "global_graphics", "gpu_sync_strict", "RSX_VK_SYNC", "RSX_VK_SYNC", TOGGLE, LIVE, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "barrier", "Barreira completa", "Full barrier", "global_graphics", "draw_batch_full_barrier", "VK_DRAW_BATCH_FULL_BARRIER", "VK_DRAW_BATCH_FULL_BARRIER", TOGGLE, LIVE, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "fpslog", "Telemetria de FPS", "FPS telemetry", "global_graphics", "fps_logging", "PS3RECOMP_VK_FPS", "PS3RECOMP_VK_FPS", TOGGLE, LIVE, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "batch", "Draw batching", "Draw batching", "global_graphics", "draw_batching", "VK_DRAW_BATCH", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "direct", "Direct present", "Direct present", "global_graphics", "direct_present", "PS3RECOMP_VK_DIRECT_PRESENT", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "gshader", "Programas guest", "Guest shader programs", "global_graphics", "guest_shader_programs", "PS3RECOMP_VK_GUEST_PROGRAMS", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "pcache", "Cache de pipeline", "Pipeline cache", "global_graphics", "pipeline_cache_enabled", "PS3RECOMP_VK_PIPELINE_CACHE", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "shmode", "Modo de shader", "Shader mode", "global_graphics", "shader_mode", "PS3RECOMP_VK_SHADER_MODE", NULL, CHOICE, RESTART, CAT_PERF, 0, 1, 1, L_SHMODE, 2 },
    { "sworkers", "Workers de shader", "Shader workers", "global_graphics", "shader_workers", "PS3RECOMP_VK_SHADER_WORKERS", NULL, RANGE, RESTART, CAT_PERF, 0, 8, 1, NULL, 0 },
    { "wcb", "Escrever color buffers", "Write color buffers", "global_graphics", "write_color_buffers", "PS3RECOMP_RSX_WCB", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "wdb", "Escrever depth buffer", "Write depth buffer", "global_graphics", "write_depth_buffer", "PS3RECOMP_RSX_WDB", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "rcb", "Ler color buffers", "Read color buffers", "global_graphics", "read_color_buffers", "PS3RECOMP_RSX_RCB", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "rdb", "Ler depth buffer", "Read depth buffer", "global_graphics", "read_depth_buffer", "PS3RECOMP_RSX_RDB", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "strict", "Renderização estrita", "Strict rendering", "global_graphics", "strict_rendering_mode", "PS3RECOMP_RSX_STRICT", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "rsxmt", "RSX multithread", "Multithreaded RSX", "global_graphics", "multithreaded_rsx", "PS3RECOMP_RSX_MT", NULL, TOGGLE, RESTART, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "zcull", "Desligar ZCull", "Disable ZCull", "global_graphics", "disable_zcull_occlusion", "PS3RECOMP_RSX_ZCULL", NULL, TOGGLE, UNAVAIL, CAT_PERF, 0, 1, 1, L_ONOFF, 2 },
    { "mute", "Silenciar", "Mute", "global_audio", "muted", "PS3_MUTE", NULL, TOGGLE, LIVE, CAT_AUDIO, 0, 1, 1, L_ONOFF, 2 },
    { "audio", "Áudio ligado", "Audio enabled", "global_audio", "enabled", "SONIC4_AUDIO_OFF", NULL, TOGGLE, RESTART, CAT_AUDIO, 0, 1, 1, L_ONOFF, 2 },
    { "buf", "Buffer de áudio (ms)", "Audio buffer (ms)", "global_audio", "buffer_ms", "PS3_AUDIO_BUF_MS", NULL, RANGE, RESTART, CAT_AUDIO, 0, 120, 5, NULL, 0 },
    { "downmix", "Downmixer", "Downmixer", "global_audio", "downmixer_enabled", "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1", NULL, TOGGLE, RESTART, CAT_AUDIO, 0, 1, 1, L_ONOFF, 2 },
    { "kbd", "Teclado", "Keyboard", "global_input", "keyboard_enabled", "PAD_NO_KEYBOARD", NULL, TOGGLE, LIVE, CAT_CTRL, 0, 1, 1, L_ONOFF, 2 },
    { "enter", "Botão de confirmar", "Confirm button", "global_input", "enter_button", "PS3_ENTER_BUTTON", NULL, CHOICE, LIVE, CAT_CTRL, 0, 1, 1, L_ENTER, 2 },
#ifdef SONIC4_ABILITIES
    { "ddash", "Drop Dash", "Drop Dash", "global_input.gameplay", "drop_dash", "SONIC4_DROP_DASH", NULL, CHOICE, LIVE, CAT_GAME, 0, 2, 1, L_DROP, 3 },
    { "peel", "Peel Out (cima + X)", "Peel Out (up + X)", "global_input.gameplay", "peel_out", "SONIC4_PEEL_OUT", NULL, TOGGLE, LIVE, CAT_GAME, 0, 1, 1, L_ONOFF, 2 },
    { "smusic", "Música do Super Sonic", "Super Sonic music", "global_input.gameplay", "super_sonic_music", "SONIC4_SUPER_MUSIC", NULL, CHOICE, LIVE, CAT_GAME, 0, 1, 1, L_MUSIC, 2 },
#endif
    { "tnotify", "Avisos de troféu", "Trophy notices", "achievements", "notifications", "SONIC4_TROPHY_NOTIFY", NULL, TOGGLE, LIVE, CAT_UI, 0, 1, 1, L_ONOFF, 2 },
    { "tsound", "Som do troféu", "Trophy sound", "achievements", "sound", "SONIC4_TROPHY_SOUND", NULL, TOGGLE, LIVE, CAT_UI, 0, 1, 1, L_ONOFF, 2 },
    { "tanim", "Animação do troféu", "Trophy animation", "achievements", "animations", "SONIC4_TROPHY_ANIM", NULL, TOGGLE, LIVE, CAT_UI, 0, 1, 1, L_ONOFF, 2 },
    { "tingame", "Troféu durante a fase", "Trophy during play", "achievements", "show_during_gameplay", "SONIC4_TROPHY_INGAME", NULL, TOGGLE, LIVE, CAT_UI, 0, 1, 1, L_ONOFF, 2 },
    { "tdur", "Duração do aviso (ms)", "Notice duration (ms)", "achievements", "duration_ms", "SONIC4_TROPHY_NOTIFY_MS", NULL, RANGE, LIVE, CAT_UI, 1500, 12000, 250, NULL, 0 },
};
enum { OPT_N = (int)(sizeof OPTS / sizeof OPTS[0]) };

static const char* const CAT_PT[CAT_N] = { "Vídeo", "Desempenho", "Áudio", "Controles", "Interface", "Jogo" };
static const char* const CAT_EN[CAT_N] = { "Video", "Performance", "Audio", "Controls", "Interface", "Game" };

static int s_open, s_dirty, s_pt = 1, s_cat, s_row, s_in_list, s_scroll;
static int s_applied[OPT_N], s_pending[OPT_N], s_restart[OPT_N];
static unsigned s_version = 1, s_drawn;
static uint8_t* s_rgba;
static int s_w, s_h, s_out_w, s_out_h;
static uint16_t s_pad_prev;
static int s_combo_latch, s_key_latch, s_eat;
static long long s_save_at, s_nav_at;
static char s_cfg[1024], s_live[1024], s_lang[16];
static stbtt_fontinfo s_font;
static int s_font_ok;

#if defined(__GNUC__)
__attribute__((weak)) void trophy_overlay_configure_from_env(void) {}
#else
void trophy_overlay_configure_from_env(void);
#endif
#ifdef SONIC4_ABILITIES
void sonic4_abilities_reload(void);
#endif

static long long now_ms(void)
{
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}

static int env_on_present(const char* name)
{
    const char* e = getenv(name);
    return e && *e;
}

static int env_flag(const char* name, int def)
{
    const char* e = getenv(name);
    if (!e || !*e) return def;
    return e[0] != '0';
}

static void setenv_s(const char* k, const char* v)
{
#ifdef _WIN32
    _putenv_s(k, v);
#else
    setenv(k, v, 1);
#endif
}

static void unsetenv_s(const char* k)
{
#ifdef _WIN32
    _putenv_s(k, "");
#else
    unsetenv(k);
#endif
}

static int parse_choice_env(const Opt* o)
{
    const char* e = getenv(o->env);
    if (!strcmp(o->id, "filter")) return e && (*e == 'n' || *e == 'N');
    if (!strcmp(o->id, "aniso")) {
        const int n = e ? atoi(e) : 0;
        return n >= 16 ? 4 : n >= 8 ? 3 : n >= 4 ? 2 : n >= 2 ? 1 : 0;
    }
    if (!strcmp(o->id, "present")) {
        if (e && (*e == 'm' || *e == 'M')) return 1;
        if (e && (*e == 'i' || *e == 'I')) return 2;
        return 0;
    }
    if (!strcmp(o->id, "fps")) {
        const int n = e ? atoi(e) : 60;
        for (int i = 0; i < 5; i++) if (V_FPS[i] == n) return i;
        return n <= 0 ? 4 : 1;
    }
    if (!strcmp(o->id, "quality")) {
        if (!e) return 0;
        if (!strcmp(e, "low") || !strcmp(e, "1")) return 1;
        if (!strcmp(e, "high") || !strcmp(e, "2")) return 2;
        if (!strcmp(e, "ultra") || !strcmp(e, "3")) return 3;
        return 0;
    }
    if (!strcmp(o->id, "msaa")) {
        if (e && (!strcmp(e, "auto") || !strcmp(e, "Auto"))) return 1;
        const int n = e ? atoi(e) : 0;
        return n >= 8 ? 4 : n >= 4 ? 3 : n >= 2 ? 2 : 0;
    }
    if (!strcmp(o->id, "enter")) return e && (!strcmp(e, "circle") || !strcmp(e, "0"));
    if (!strcmp(o->id, "smusic")) return e && !strcmp(e, "stage");
    if (!strcmp(o->id, "ddash")) return !e ? 0 : !strcmp(e, "square") ? 1 : !strcmp(e, "jump") ? 2 : 0;
    if (!strcmp(o->id, "backend")) return e && (e[0] == 'o' || e[0] == 'O' || e[0] == 'g' || e[0] == 'G');
    if (!strcmp(o->id, "display")) return env_flag("PS3RECOMP_FULLSCREEN", 0) || env_flag("PS3RECOMP_VK_FULLSCREEN", 0);
    if (!strcmp(o->id, "aspect")) {
        if (e && strstr(e, "4:3")) return 2;
        if (e && strstr(e, "16:9")) return 1;
        if (e && (*e == 's' || *e == 'S')) return 3;
        return 0;
    }
    if (!strcmp(o->id, "ps3res")) {
        if (e && strstr(e, "720")) return 1;
        if (e && strstr(e, "1080")) return 2;
        return 0;
    }
    if (!strcmp(o->id, "shmode")) return e && (!strcmp(e, "async") || !strcmp(e, "async_mt"));
    return 0;
}

static int using_opengl(void)
{
    const char* b = getenv("PS3RECOMP_GRAPHICS_BACKEND");
    return b && (b[0] == 'o' || b[0] == 'O' || b[0] == 'g' || b[0] == 'G');
}

static int vulkan_live_only(const Opt* o)
{
    return o->live_key && strcmp(o->id, "fps") && strcmp(o->id, "wait");
}

static int opt_mode(int i)
{
    const Opt* o = &OPTS[i];
    if (o->apply == UNAVAIL) return UNAVAIL;
#ifdef __SWITCH__
    if ((o->cat == CAT_VIDEO || o->cat == CAT_PERF) && o->apply == LIVE) return RESTART;
#endif
    if (using_opengl() && vulkan_live_only(o) && o->apply == LIVE) return RESTART;
    return o->apply;
}

static int live_index_fps(int fps)
{
    for (int i = 0; i < 5; i++) if (V_FPS[i] == fps) return i;
    return fps <= 0 ? 4 : 1;
}

static int live_index_aniso(int n)
{
    return n >= 16 ? 4 : n >= 8 ? 3 : n >= 4 ? 2 : n >= 2 ? 1 : 0;
}

static int read_value(int i)
{
    const Opt* o = &OPTS[i];
    /* Live graphics follow the same source the renderer polls: the live file
     * wins over a stale process environment. */
    if (o->live_key) {
        if (!strcmp(o->id, "filter")) return gfx_live(GFX_NEAREST) ? 1 : 0;
        if (!strcmp(o->id, "aniso")) return live_index_aniso(gfx_live(GFX_ANISO));
        if (!strcmp(o->id, "present")) return gfx_live(GFX_PRESENT_MODE);
        if (!strcmp(o->id, "fps")) return live_index_fps(gfx_live(GFX_FPS_LIMIT));
        if (!strcmp(o->id, "wait")) {
            int n = gfx_live(GFX_FRAME_WAIT);
            if (n < o->min) n = o->min;
            if (n > o->max) n = o->max;
            return n;
        }
        if (!strcmp(o->id, "quality")) return gfx_live(GFX_QUALITY);
        if (!strcmp(o->id, "sync")) return gfx_live(GFX_GPU_SYNC) ? 1 : 0;
        if (!strcmp(o->id, "barrier")) return gfx_live(GFX_FULL_BARRIER) > 0 ? 1 : 0;
        if (!strcmp(o->id, "fpslog")) return gfx_live(GFX_FPS_LOG) ? 1 : 0;
    }
    if (o->kind == CHOICE) return parse_choice_env(o);
    if (o->kind == RANGE) {
        const char* e = getenv(o->env);
        int n = e ? atoi(e) : ( !strcmp(o->id, "width") ? 1920 : !strcmp(o->id, "height") ? 1080 : !strcmp(o->id, "tdur") ? 4500 : 0 );
        if (n < o->min) n = o->min;
        if (n > o->max) n = o->max;
        if (o->step > 1) n = o->min + ((n - o->min) / o->step) * o->step;
        return n;
    }
    if (!strcmp(o->id, "mute")) return env_on_present("PS3_MUTE") && !env_on_present("SONIC4_AUDIO_OFF");
    if (!strcmp(o->id, "audio")) return !env_on_present("SONIC4_AUDIO_OFF");
    if (!strcmp(o->id, "kbd")) return !env_on_present("PAD_NO_KEYBOARD");
    if (!strcmp(o->id, "peel")) return getenv("SONIC4_PEEL_OUT") != NULL;
    if (!strcmp(o->id, "tnotify") || !strcmp(o->id, "tsound") || !strcmp(o->id, "tanim") || !strcmp(o->id, "tingame"))
        return env_flag(o->env, 1);
    if (!strcmp(o->id, "sync") || !strcmp(o->id, "barrier") || !strcmp(o->id, "fpslog")
        || !strcmp(o->id, "wcb") || !strcmp(o->id, "wdb") || !strcmp(o->id, "rcb") || !strcmp(o->id, "rdb")
        || !strcmp(o->id, "strict") || !strcmp(o->id, "rsxmt") || !strcmp(o->id, "zcull"))
        return env_flag(o->env, 0);
    if (!strcmp(o->id, "pcache")) {
        const char* e = getenv(o->env);
        return !(e && !strcmp(e, "off"));
    }
    return env_flag(o->env, 1);
}

static void apply_live_env(int i, int v)
{
    const Opt* o = &OPTS[i];
    char buf[32];
    if (!strcmp(o->id, "filter")) setenv_s(o->env, v ? "nearest" : "linear");
    else if (!strcmp(o->id, "aniso")) {
        const char* t[] = { "auto", "2", "4", "8", "16" };
        setenv_s(o->env, t[v < 0 ? 0 : v > 4 ? 4 : v]);
    } else if (!strcmp(o->id, "present")) {
        const char* t[] = { "fifo", "mailbox", "immediate" };
        setenv_s(o->env, t[v < 0 ? 0 : v > 2 ? 2 : v]);
    } else if (!strcmp(o->id, "fps")) {
        snprintf(buf, sizeof buf, "%d", V_FPS[v < 0 ? 1 : v > 4 ? 4 : v]);
        setenv_s(o->env, buf);
        frame_clock_set_present_fps((unsigned)V_FPS[v < 0 ? 1 : v > 4 ? 4 : v]);
    } else if (!strcmp(o->id, "quality")) {
        const char* t[] = { "auto", "low", "high", "ultra" };
        setenv_s(o->env, t[v < 0 ? 0 : v > 3 ? 3 : v]);
    } else if (!strcmp(o->id, "enter")) setenv_s(o->env, v ? "circle" : "cross");
    else if (!strcmp(o->id, "smusic")) {
        if (v) setenv_s(o->env, "stage"); else unsetenv_s(o->env);
    } else if (!strcmp(o->id, "mute")) {
        if (v) setenv_s("PS3_MUTE", "1"); else unsetenv_s("PS3_MUTE");
    } else if (!strcmp(o->id, "kbd")) {
        if (v) unsetenv_s("PAD_NO_KEYBOARD"); else setenv_s("PAD_NO_KEYBOARD", "1");
    } else if (!strcmp(o->id, "ddash")) {
        if (v) setenv_s(o->env, v == 2 ? "jump" : "square"); else unsetenv_s(o->env);
    } else if (!strcmp(o->id, "peel")) {
        if (v) setenv_s(o->env, "1"); else unsetenv_s(o->env);
    } else if (o->kind == RANGE) {
        snprintf(buf, sizeof buf, "%d", v);
        setenv_s(o->env, buf);
    } else {
        setenv_s(o->env, v ? "1" : "0");
    }
#ifdef SONIC4_ABILITIES
    if (!strcmp(o->id, "ddash") || !strcmp(o->id, "peel") || !strcmp(o->id, "smusic"))
        sonic4_abilities_reload();
#endif
    if (!strncmp(o->id, "t", 1) && o->cat == CAT_UI) trophy_overlay_configure_from_env();
}

static int live_key_line(const char* line)
{
    for (int i = 0; i < OPT_N; i++) {
        const char* k = OPTS[i].live_key;
        size_t n;
        if (!k) continue;
        n = strlen(k);
        if (!strncmp(line, k, n) && line[n] == '=') return 1;
    }
    return 0;
}

static void write_live_file(void)
{
    if (!s_live[0]) return;
    char tmp[1100];
    char* old = NULL;
    size_t n = 0;
    FILE* in = fopen(s_live, "rb");
    snprintf(tmp, sizeof tmp, "%s.tmp", s_live);
    FILE* f = fopen(tmp, "wb");
    if (!f) { if (in) fclose(in); return; }
    if (in) {
        old = (char*)malloc(1 << 20);
        if (old) { n = fread(old, 1, (1 << 20) - 1, in); old[n] = 0; }
        fclose(in);
    }
    if (old) {
        for (char* l = old; *l; ) {
            char* e = strchr(l, '\n');
            size_t len = e ? (size_t)(e - l) : strlen(l);
            if (len && !live_key_line(l)) { fwrite(l, 1, len, f); fputc('\n', f); }
            l += len + (e ? 1 : 0);
        }
        free(old);
    }
    for (int i = 0; i < OPT_N; i++) {
        const Opt* o = &OPTS[i];
        if (!o->live_key || opt_mode(i) != LIVE) continue;
        const char* e = getenv(o->live_key);
        if (e) fprintf(f, "%s=%s\n", o->live_key, e);
    }
    fclose(f);
#ifdef _WIN32
    MoveFileExA(tmp, s_live, MOVEFILE_REPLACE_EXISTING);
#else
    rename(tmp, s_live);
#endif
    gfx_live_reload();
}

static int toml_replace(char* text, size_t cap, const char* table, const char* key, const char* value)
{
    char header[80], line[160], *p, *end;
    snprintf(header, sizeof header, "[%s]", table);
    p = strstr(text, header);
    if (!p) {
        size_t n = strlen(text);
        if (n + 80 >= cap) return 0;
        snprintf(text + n, cap - n, "\n[%s]\n%s = %s\n", table, key, value);
        return 1;
    }
    end = strstr(p + 1, "\n[");
    if (!end) end = text + strlen(text);
    snprintf(line, sizeof line, "\n%s", key);
    char* k = strstr(p, line);
    if (!k || k > end) {
        /* try start of table body */
        k = strstr(p, key);
        if (!k || k > end) {
            size_t at = (size_t)(end - text), n = strlen(text), add;
            char ins[180];
            snprintf(ins, sizeof ins, "%s = %s\n", key, value);
            add = strlen(ins);
            if (n + add + 1 >= cap) return 0;
            memmove(text + at + add, text + at, n - at + 1);
            memcpy(text + at, ins, add);
            return 1;
        }
    } else k++;
    char* eq = strchr(k, '=');
    char* nl = strchr(k, '\n');
    if (!eq || !nl || eq > nl) return 0;
    char rebuilt[8192];
    size_t pre = (size_t)(eq + 1 - text);
    if (pre + strlen(value) + strlen(nl) + 2 >= sizeof rebuilt) return 0;
    memcpy(rebuilt, text, pre);
    rebuilt[pre] = ' ';
    strcpy(rebuilt + pre + 1, value);
    strcat(rebuilt, nl);
    if (strlen(rebuilt) >= cap) return 0;
    strcpy(text, rebuilt);
    return 1;
}

static void toml_value(const Opt* o, int v, char* out, size_t cap)
{
    if (!strcmp(o->id, "filter")) snprintf(out, cap, "\"%s\"", v ? "Nearest" : "Bilinear");
    else if (!strcmp(o->id, "aniso")) {
        const int n[] = { 0, 2, 4, 8, 16 };
        snprintf(out, cap, "%d", n[v < 0 ? 0 : v > 4 ? 4 : v]);
    } else if (!strcmp(o->id, "present")) {
        const char* t[] = { "Fifo", "Mailbox", "Immediate" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 2 ? 2 : v]);
    } else if (!strcmp(o->id, "fps")) snprintf(out, cap, "%d", V_FPS[v < 0 ? 1 : v > 4 ? 4 : v]);
    else if (!strcmp(o->id, "quality")) {
        const char* t[] = { "Auto", "Low", "High", "Ultra" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 3 ? 3 : v]);
    } else if (!strcmp(o->id, "msaa")) {
        const char* t[] = { "Disabled", "Auto", "Msaa2x", "Msaa4x", "Msaa8x" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 4 ? 4 : v]);
    } else if (!strcmp(o->id, "enter")) snprintf(out, cap, "\"%s\"", v ? "Circle" : "Cross");
    else if (!strcmp(o->id, "ddash")) {
        const char* t[] = { "Off", "OnSquare", "OnCross" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 2 ? 2 : v]);
    } else if (!strcmp(o->id, "smusic")) snprintf(out, cap, "\"%s\"", v ? "KeepStageMusic" : "SpecialTheme");
    else if (!strcmp(o->id, "backend")) snprintf(out, cap, "\"%s\"", v ? "OpenGL" : "Vulkan");
    else if (!strcmp(o->id, "display")) snprintf(out, cap, "\"%s\"", v ? "BorderlessFullscreen" : "Windowed");
    else if (!strcmp(o->id, "aspect")) {
        const char* t[] = { "Auto", "Ratio16x9", "Ratio4x3", "Stretch" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 3 ? 3 : v]);
    } else if (!strcmp(o->id, "ps3res")) {
        const char* t[] = { "Auto", "P720", "P1080" };
        snprintf(out, cap, "\"%s\"", t[v < 0 ? 0 : v > 2 ? 2 : v]);
    } else if (!strcmp(o->id, "shmode")) snprintf(out, cap, "\"%s\"", v ? "AsyncMultiThreaded" : "Sync");
    else if (o->kind == RANGE) snprintf(out, cap, "%d", v);
    else snprintf(out, cap, "%s", v ? "true" : "false");
}

static void save_config(void)
{
    if (!s_cfg[0]) return;
    FILE* f = fopen(s_cfg, "rb");
    char* text = (char*)malloc(65536);
    size_t n = 0;
    if (!text) return;
    if (f) { n = fread(text, 1, 65535, f); fclose(f); }
    text[n] = 0;
    for (int i = 0; i < OPT_N; i++) {
        char val[64];
        const char* table = OPTS[i].toml_table;
        const char* key = OPTS[i].toml_key;
        if (opt_mode(i) == UNAVAIL) continue;
        toml_value(&OPTS[i], s_pending[i], val, sizeof val);
        toml_replace(text, 65536, table, key, val);
    }
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", s_cfg);
    f = fopen(tmp, "wb");
    if (f) {
        fwrite(text, 1, strlen(text), f);
        fclose(f);
#ifdef _WIN32
        MoveFileExA(tmp, s_cfg, MOVEFILE_REPLACE_EXISTING);
#else
        rename(tmp, s_cfg);
#endif
    }
    free(text);
    s_dirty = 0;
}

static void find_paths(void)
{
    const char* cfg = getenv("SONIC4_CONFIG_FILE");
    const char* live = getenv("PS3RECOMP_GRAPHICS_CONFIG");
    const char* lang = getenv("SONIC4_LANG");
    if (!lang) lang = getenv("PS3_LANG");
    s_pt = !(lang && lang[0] == 'e' && lang[1] == 'n');
    s_lang[0] = 0;
    if (lang && *lang) snprintf(s_lang, sizeof s_lang, "%s", lang);
    if (cfg && *cfg) snprintf(s_cfg, sizeof s_cfg, "%s", cfg);
    if (live && *live) snprintf(s_live, sizeof s_live, "%s", live);
    if (!s_cfg[0]) {
#ifdef _WIN32
        const char* app = getenv("LOCALAPPDATA");
        if (app) snprintf(s_cfg, sizeof s_cfg, "%s\\Sonic4Recomp\\Config\\launcher_config.toml", app);
#else
        const char* home = getenv("HOME");
        const char* data = getenv("RECOMPLAUNCHER_DATA");
        if (data && *data) snprintf(s_cfg, sizeof s_cfg, "%s/Config/launcher_config.toml", data);
        else if (home) snprintf(s_cfg, sizeof s_cfg, "%s/.local/share/Sonic4Recomp/Config/launcher_config.toml", home);
#endif
    }
    if (!s_live[0] && s_cfg[0]) {
        snprintf(s_live, sizeof s_live, "%s", s_cfg);
        char* slash = strrchr(s_live, '/');
#ifdef _WIN32
        if (!slash) slash = strrchr(s_live, '\\');
#endif
        if (slash) strcpy(slash + 1, "graphics_live.conf");
    }
    if (!s_lang[0] && s_cfg[0]) {
        FILE* f = fopen(s_cfg, "rb");
        char line[256];
        if (f) {
            while (fgets(line, sizeof line, f)) {
                const char* p = line;
                while (*p == ' ' || *p == '\t') p++;
                if (!strncmp(p, "language", 8)) {
                    const char* q = strchr(p, '"');
                    if (q && q[1]) {
                        s_pt = !(q[1] == 'e' && q[2] == 'n');
                        snprintf(s_lang, sizeof s_lang, "%s", q + 1);
                    }
                    break;
                }
            }
            fclose(f);
        }
    }
}

static void load_font(void)
{
    s_font_ok = stbtt_InitFont(&s_font, settings_menu_font, 0);
}

static void blend(uint8_t* d, int r, int g, int b, int a)
{
    d[0] = (uint8_t)((r * a + d[0] * (255 - a)) / 255);
    d[1] = (uint8_t)((g * a + d[1] * (255 - a)) / 255);
    d[2] = (uint8_t)((b * a + d[2] * (255 - a)) / 255);
    d[3] = (uint8_t)(a + d[3] * (255 - a) / 255);
}

static void fill(int x, int y, int w, int h, int r, int g, int b, int a)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > s_w) w = s_w - x;
    if (y + h > s_h) h = s_h - y;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            blend(s_rgba + ((y + j) * s_w + x + i) * 4, r, g, b, a);
}

static void round_rect(int x, int y, int w, int h, int rad, int r, int g, int b, int a)
{
    fill(x + rad, y, w - 2 * rad, h, r, g, b, a);
    fill(x, y + rad, w, h - 2 * rad, r, g, b, a);
    for (int j = 0; j < rad; j++)
        for (int i = 0; i < rad; i++) {
            const int dx = rad - i, dy = rad - j;
            if (dx * dx + dy * dy <= rad * rad) {
                blend(s_rgba + ((y + j) * s_w + x + i) * 4, r, g, b, a);
                blend(s_rgba + ((y + j) * s_w + x + w - 1 - i) * 4, r, g, b, a);
                blend(s_rgba + ((y + h - 1 - j) * s_w + x + i) * 4, r, g, b, a);
                blend(s_rgba + ((y + h - 1 - j) * s_w + x + w - 1 - i) * 4, r, g, b, a);
            }
        }
}

static int utf8_next(const char** s)
{
    const unsigned char* p = (const unsigned char*)*s;
    int c;
    if (p[0] < 0x80) { c = p[0]; *s += 1; return c; }
    if ((p[0] & 0xE0) == 0xC0 && p[1] && (p[1] & 0xC0) == 0x80) {
        c = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        *s += 2;
        return c;
    }
    if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2] && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        c = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        *s += 3;
        return c;
    }
    c = p[0];
    *s += 1;
    return c;
}

static int text_width(const char* s, float px)
{
    if (!s_font_ok) return (int)strlen(s) * (int)(px * 0.5f);
    const float scale = stbtt_ScaleForPixelHeight(&s_font, px);
    int x = 0;
    while (*s) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&s_font, utf8_next(&s), &adv, &lsb);
        x += (int)(adv * scale);
    }
    return x;
}

static void draw_text(int x, int y, const char* s, float px, int r, int g, int b)
{
    if (!s_font_ok) return;
    const float scale = stbtt_ScaleForPixelHeight(&s_font, px);
    int ascent, descent, line;
    stbtt_GetFontVMetrics(&s_font, &ascent, &descent, &line);
    const int baseline = y + (int)(ascent * scale);
    while (*s) {
        int adv, lsb, x0, y0, x1, y1, gw, gh;
        const int cp = utf8_next(&s);
        stbtt_GetCodepointHMetrics(&s_font, cp, &adv, &lsb);
        stbtt_GetCodepointBitmapBox(&s_font, cp, scale, scale, &x0, &y0, &x1, &y1);
        gw = x1 - x0; gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            unsigned char* bmp = (unsigned char*)malloc((size_t)gw * (size_t)gh);
            if (bmp) {
                stbtt_MakeCodepointBitmap(&s_font, bmp, gw, gh, gw, scale, scale, cp);
                for (int j = 0; j < gh; j++)
                    for (int i = 0; i < gw; i++) {
                        const int px_ = x + (int)(lsb * scale) + x0 + i;
                        const int py = baseline + y0 + j;
                        if (px_ >= 0 && py >= 0 && px_ < s_w && py < s_h)
                            blend(s_rgba + (py * s_w + px_) * 4, r, g, b, bmp[j * gw + i]);
                    }
                free(bmp);
            }
        }
        x += (int)(adv * scale);
    }
}

static int cat_count(int cat)
{
    int n = 0;
    for (int i = 0; i < OPT_N; i++) if (OPTS[i].cat == cat) n++;
    return n;
}

static int cat_index(int cat, int row)
{
    int n = 0;
    for (int i = 0; i < OPT_N; i++) if (OPTS[i].cat == cat) {
        if (n == row) return i;
        n++;
    }
    return -1;
}

static const char* value_text(int i, char* buf, size_t cap)
{
    const Opt* o = &OPTS[i];
    const int v = s_pending[i];
    if (o->kind == RANGE) { snprintf(buf, cap, "%d", v); return buf; }
    if (o->labels && v >= 0 && v < o->nlabels) return o->labels[v];
    return v ? (s_pt ? "Sim" : "Yes") : (s_pt ? "Não" : "No");
}

static int vis_rows(void)
{
    const int top = s_h / 18, bar_h = s_h / 11, row_h = s_h / 16;
    int n = (s_h - bar_h - (top + bar_h + s_h / 24) - 8) / row_h;
    return n < 1 ? 1 : n;
}

static void keep_row_visible(void)
{
    const int vis = vis_rows();
    if (s_row < s_scroll) s_scroll = s_row;
    if (s_row >= s_scroll + vis) s_scroll = s_row - vis + 1;
    if (s_scroll < 0) s_scroll = 0;
}

static void chevron_bg(void)
{
    fill(0, 0, s_w, s_h, 92, 168, 230, 210);
    for (int y = 0; y < s_h; y += 28) {
        fill(0, y, s_w, 10, 255, 255, 255, 28);
        for (int x = 0; x < s_w; x += 36)
            fill(x + ((y / 28) & 1) * 18, y + 10, 18, 8, 255, 255, 255, 18);
    }
}

static void gloss_button(int x, int y, int w, int h, int selected)
{
    round_rect(x, y, w, h, h / 2, selected ? 28 : 10, selected ? 92 : 28, selected ? 188 : 78, 245);
    fill(x + 8, y + 3, w - 16, h / 3, 255, 255, 255, selected ? 55 : 28);
    if (selected) fill(x, y + h - 4, w, 4, 255, 210, 70, 230);
}

static void redraw(void)
{
    if (!s_rgba) return;
    memset(s_rgba, 0, (size_t)s_w * (size_t)s_h * 4);
    chevron_bg();
    const int top = s_h / 18, bar_h = s_h / 11;
    round_rect(s_w / 18, top, s_w / 3, bar_h - 6, (bar_h - 6) / 2, 245, 248, 255, 240);
    fill(s_w / 18, top + bar_h - 10, s_w / 3, 4, 40, 110, 210, 255);
    draw_text(s_w / 18 + 22, top + bar_h / 5, s_pt ? "Configurações" : "Settings", (float)bar_h * 0.42f, 20, 70, 150);

    const int left = s_w / 18, cat_w = s_w / 4, row_h = s_h / 16;
    int y = top + bar_h + s_h / 24;
    for (int c = 0; c < CAT_N; c++) {
        if (!cat_count(c)) continue;
        const int sel = !s_in_list && c == s_cat;
        gloss_button(left, y, cat_w, row_h - 8, sel);
        draw_text(left + 22, y + 6, s_pt ? CAT_PT[c] : CAT_EN[c], (float)row_h * 0.40f,
                  sel ? 255 : 210, sel ? 230 : 220, sel ? 90 : 235);
        y += row_h;
    }

    const int rx = left + cat_w + s_w / 30, rw = s_w - rx - left;
    y = top + bar_h + s_h / 24;
    const int n = cat_count(s_cat), vis = vis_rows();
    keep_row_visible();
    for (int r = s_scroll; r < n && r < s_scroll + vis; r++) {
        const int i = cat_index(s_cat, r);
        const int sel = s_in_list && r == s_row;
        const int mode = opt_mode(i);
        char buf[32];
        gloss_button(rx, y, rw, row_h - 8, sel);
        draw_text(rx + 22, y + 4, s_pt ? OPTS[i].pt : OPTS[i].en, (float)row_h * 0.36f, 255, 255, 255);
        const char* vt = mode == UNAVAIL ? (s_pt ? "Indisponível" : "Unavailable") : value_text(i, buf, sizeof buf);
        draw_text(rx + rw - 24 - text_width(vt, (float)row_h * 0.36f), y + 4, vt, (float)row_h * 0.36f,
                  sel ? 255 : 255, sel ? 220 : 230, sel ? 80 : 140);
        if (s_restart[i] || mode == RESTART)
            draw_text(rx + 22, y + row_h / 2 - 2, s_pt ? "próxima inicialização" : "next start", (float)row_h * 0.20f, 190, 220, 255);
        y += row_h;
    }

    fill(0, s_h - bar_h, s_w, bar_h, 8, 8, 10, 235);
#ifdef __SWITCH__
    draw_text(s_w / 18, s_h - bar_h + bar_h / 4,
              s_pt ? "Cima/Baixo  Esq/Dir ajustar  Confirmar  Voltar    L3+R3"
                   : "Up/Down  Left/Right adjust  Confirm  Back    L3+R3",
              (float)bar_h * 0.28f, 230, 235, 245);
#else
    draw_text(s_w / 18, s_h - bar_h + bar_h / 4,
              s_pt ? "Cima/Baixo  Esq/Dir ajustar  Confirmar  Voltar    F1 ou Select+Start"
                   : "Up/Down  Left/Right adjust  Confirm  Back    F1 or Select+Start",
              (float)bar_h * 0.28f, 230, 235, 245);
#endif
    s_drawn = ++s_version;
}

static void ensure_buffer(int width, int height)
{
    int w = width, h = height;
    if (w > 1920) { h = (int)((long)h * 1920 / w); w = 1920; }
    if (h > 1080) { w = (int)((long)w * 1080 / h); h = 1080; }
    if (w < 320) w = 320;
    if (h < 180) h = 180;
    if (s_rgba && s_w == w && s_h == h) return;
    free(s_rgba);
    s_w = w; s_h = h;
    s_rgba = (uint8_t*)malloc((size_t)w * (size_t)h * 4);
    s_drawn = 0;
}

static void change_row(int delta)
{
    const int i = cat_index(s_cat, s_row);
    if (i < 0) return;
    const Opt* o = &OPTS[i];
    int v = s_pending[i] + delta;
    if (o->kind == TOGGLE) v = !s_pending[i];
    if (o->kind == CHOICE) {
        if (v < 0) v = o->nlabels - 1;
        if (v >= o->nlabels) v = 0;
    } else if (o->kind == RANGE) {
        const int step = o->step > 0 ? o->step : 1;
        v = s_pending[i] + delta * step;
        if (v < o->min) v = o->min;
        if (v > o->max) v = o->max;
    }
    if (opt_mode(i) == UNAVAIL) return;
    s_pending[i] = v;
    if (opt_mode(i) == LIVE) {
        apply_live_env(i, v);
        s_applied[i] = v;
        write_live_file();
        fprintf(stderr, "[settings] %s=%d live\n", o->id, v);
    } else {
        s_restart[i] = v != s_applied[i];
        fprintf(stderr, "[settings] %s=%d pending restart\n", o->id, v);
    }
    s_dirty = 1;
    s_save_at = now_ms() + 400;
    s_drawn = 0;
}

static void move_sel(int d)
{
    if (!s_in_list) {
        do { s_cat = (s_cat + d + CAT_N) % CAT_N; } while (!cat_count(s_cat));
    } else {
        const int n = cat_count(s_cat);
        if (n) s_row = (s_row + d + n) % n;
        keep_row_visible();
    }
    s_drawn = 0;
}

void settings_menu_start(void)
{
    static int once;
    if (once) return;
    once = 1;
    find_paths();
    load_font();
    for (int i = 0; i < OPT_N; i++) s_applied[i] = s_pending[i] = read_value(i);
    fprintf(stderr, "[settings] menu ready, %d options, config=%s\n", OPT_N, s_cfg[0] ? s_cfg : "(none)");
}

int settings_menu_open(void) { return s_open; }
int settings_menu_paused(void) { return s_open; }

void settings_menu_toggle(void)
{
    settings_menu_start();
    s_open = !s_open;
    s_combo_latch = 1;
    s_key_latch = 1;
    if (s_open) {
        for (int i = 0; i < OPT_N; i++)
            if (opt_mode(i) == LIVE) s_applied[i] = s_pending[i] = read_value(i);
        s_in_list = 0;
        s_scroll = 0;
        s_drawn = 0;
        fprintf(stderr, "[settings] opened\n");
    } else {
        if (s_dirty) save_config();
        s_eat = 1;
        fprintf(stderr, "[settings] closed\n");
    }
}

void settings_menu_close(void) { if (s_open) { settings_menu_toggle(); s_eat = 1; } }

int settings_menu_key(int key, int down)
{
    settings_menu_start();
    if (!s_open) return 0;
    if (!down) { s_key_latch = 0; return 1; }
    if (s_key_latch) return 1;
    s_key_latch = 1;
    if (key == KEY_BACK || key == KEY_BACK2) {
        if (s_in_list) { s_in_list = 0; s_drawn = 0; }
        else settings_menu_close();
        return 1;
    }
    if (key == KEY_UP) move_sel(-1);
    else if (key == KEY_DOWN) move_sel(1);
    else if (key == KEY_LEFT) { if (s_in_list) change_row(-1); else move_sel(-1); }
    else if (key == KEY_RIGHT) { if (s_in_list) change_row(1); else move_sel(1); }
    else if (key == KEY_CATL) { s_in_list = 0; move_sel(-1); }
    else if (key == KEY_CATR) { s_in_list = 0; move_sel(1); }
    else if (key == KEY_CONFIRM || key == KEY_CONFIRM2) {
        if (!s_in_list) { s_in_list = 1; s_row = 0; s_drawn = 0; }
        else change_row(1);
    }
    if (s_dirty && now_ms() >= s_save_at) save_config();
    return 1;
}

int settings_menu_eat_pad(void) { return s_open || s_eat; }

void settings_menu_pad(uint16_t buttons, uint8_t lx, uint8_t ly)
{
    settings_menu_start();
    if (s_eat) {
        s_pad_prev = buttons;
        if (!buttons) s_eat = 0;
        return;
    }
    const uint16_t pressed = (uint16_t)(buttons & ~s_pad_prev);
    s_pad_prev = buttons;
#ifdef __SWITCH__
    const int combo = (buttons & PAD_L3) && (buttons & PAD_R3);
#else
    const int combo = (buttons & PAD_SELECT) && (buttons & PAD_START);
#endif
    if (combo && !s_combo_latch) { settings_menu_toggle(); s_combo_latch = 1; return; }
    if (!combo) s_combo_latch = 0;
    if (!s_open) return;
    if (pressed & PAD_UP) move_sel(-1);
    else if (pressed & PAD_DOWN) move_sel(1);
    else if (ly < 64 || ly > 192) {
        const long long t = now_ms();
        if (t >= s_nav_at) {
            move_sel(ly < 64 ? -1 : 1);
            s_nav_at = t + 180;
        }
    } else {
        s_nav_at = 0;
    }
    if (pressed & PAD_LEFT) { if (s_in_list) change_row(-1); else move_sel(-1); }
    if (pressed & PAD_RIGHT) { if (s_in_list) change_row(1); else move_sel(1); }
    if (pressed & (PAD_L1 | PAD_L2)) { s_in_list = 0; move_sel(-1); }
    if (pressed & (PAD_R1 | PAD_R2)) { s_in_list = 0; move_sel(1); }
    const int circle_ok = getenv("PS3_ENTER_BUTTON") && !strcmp(getenv("PS3_ENTER_BUTTON"), "circle");
    if (pressed & (circle_ok ? PAD_CIRCLE : PAD_CROSS)) {
        if (!s_in_list) { s_in_list = 1; s_row = 0; s_drawn = 0; }
        else change_row(1);
    }
    if (pressed & (circle_ok ? PAD_CROSS : PAD_CIRCLE) || pressed & PAD_START) {
        if (s_in_list) { s_in_list = 0; s_drawn = 0; }
        else settings_menu_close();
    }
    if (s_dirty && now_ms() >= s_save_at) save_config();
    (void)lx;
}

void settings_menu_pointer(int x, int y, int down)
{
    settings_menu_start();
    if (!s_open || !down || s_w <= 0) return;
    const int top = s_h / 18, bar_h = s_h / 11, left = s_w / 18, cat_w = s_w / 4, row_h = s_h / 16;
    int cy = top + bar_h + s_h / 24;
    const int sx = s_out_w ? x * s_w / s_out_w : x;
    const int sy = s_out_h ? y * s_h / s_out_h : y;
    for (int c = 0; c < CAT_N; c++) {
        if (!cat_count(c)) continue;
        if (sx >= left && sx < left + cat_w && sy >= cy && sy < cy + row_h) {
            s_cat = c; s_in_list = 1; s_row = 0; s_scroll = 0; s_drawn = 0; return;
        }
        cy += row_h;
    }
    const int rx = left + cat_w + s_w / 30, rw = s_w - rx - left;
    cy = top + bar_h + s_h / 24;
    for (int r = s_scroll; r < cat_count(s_cat) && r < s_scroll + vis_rows(); r++) {
        if (sx >= rx && sx < rx + rw && sy >= cy && sy < cy + row_h) {
            s_in_list = 1; s_row = r; change_row(sx > rx + rw / 2 ? 1 : -1); return;
        }
        cy += row_h;
    }
    if (sy > s_h - bar_h) settings_menu_close();
}

int settings_menu_acquire(int width, int height, settings_menu_picture* p)
{
    settings_menu_start();
    if (s_dirty && now_ms() >= s_save_at) save_config();
    if (!s_open || width <= 0 || height <= 0) return 0;
    s_out_w = width; s_out_h = height;
    ensure_buffer(width, height);
    if (!s_rgba) return 0;
    if (s_drawn != s_version) redraw();
    p->rgba = s_rgba;
    p->x = (width - s_w) / 2; p->y = (height - s_h) / 2; p->w = s_w; p->h = s_h;
    p->version = s_version;
    p->out_w = width; p->out_h = height;
    return 1;
}

void settings_menu_release(void) {}
