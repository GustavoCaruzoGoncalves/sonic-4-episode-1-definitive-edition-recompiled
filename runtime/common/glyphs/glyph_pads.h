/* What cellPad.c tells the icons about the controllers: included by it on each platform, after
 * the backends. It only looks at the state that was just read. */
#include "glyphs.h"

static uint32_t s_glyph_id[PAD_MAX_HOST_PORTS];     /* vendor and product, for the log */
static uint8_t  s_glyph_on[PAD_MAX_HOST_PORTS];
#include "host_pads.h"         /* runtime/common/controls */

static void glyph_pads_init(void)
{
    static int done;
    if (done) return;
    done = 1;
#ifdef __ANDROID__
    const int idle = GSRC_TOUCH;
#else
    const int idle = GSRC_KEYBOARD;
#endif
    glyph_init(getenv("SONIC4_GLYPHS_CONF"), idle);
    /* <language>.glyphs beside <language>.s4lp: the buttons in the translated textures. */
    const char* overlay = getenv("SONIC4_L10N_PATCH");
    const size_t n = overlay ? strlen(overlay) : 0;
    char path[1024];
    if (n > 5 && n + 3 < sizeof path && !strcmp(overlay + n - 5, ".s4lp")) {
        memcpy(path, overlay, n - 5);
        strcpy(path + n - 5, ".glyphs");
        glyph_prompts_load(path);
    }
}

static void glyph_pads_identify(int i, uint64_t now)
{
    uint16_t vid = 0, pid = 0;
    int type = 0;
#if PAD_BACKEND_SDL2
    SDL_GameController* gc = s_sdl_controllers[i];
    if (!gc) return;
    vid = SDL_GameControllerGetVendor(gc);
    pid = SDL_GameControllerGetProduct(gc);
    type = (int)SDL_GameControllerGetType(gc);
#elif PAD_BACKEND_XINPUT
    /* XInputGetCapabilitiesEx, exported by ordinal: the only way XInput names the device. */
    typedef struct { XINPUT_CAPABILITIES caps; WORD vid, pid, version, pad; DWORD reserved; } caps_ex;
    typedef DWORD (WINAPI *get_caps_ex)(DWORD, DWORD, DWORD, caps_ex*);
    static get_caps_ex get;
    static int tried;
    if (!tried) {
        tried = 1;
        HMODULE m = GetModuleHandleW(L"XInput1_4.dll");
        if (m) get = (get_caps_ex)(void (*)(void))GetProcAddress(m, (LPCSTR)108);
    }
    caps_ex c;
    memset(&c, 0, sizeof c);
    if (i < 4 && get && get(1, (DWORD)i, 0, &c) == ERROR_SUCCESS) { vid = c.vid; pid = c.pid; }
#ifdef SONIC4_WINDOWS_PADS
    if (i >= PAD_XINPUT_PORTS) { const windows_pad* w = &s_win_pads[i - PAD_XINPUT_PORTS]; vid = w->vid; pid = w->pid; type = w->type; }
#endif
#endif
    int set = glyph_set_for_device(vid, pid, type);
#if PAD_BACKEND_XINPUT
    if (set == GSET_GENERIC) set = GSET_XBOX;       /* whatever it is, it works as an Xbox controller */
#endif
    s_glyph_id[i] = (uint32_t)vid << 16 | pid;
    glyph_pad_connected(i, set, now);
    fprintf(stderr, "[glyphs] port %d: %04x:%04x type %d -> icon set %d\n", i, vid, pid, type, set);
}

/* The game plays from port 0 alone, so the controller in use has to be the one behind it: else
 * its icons would show and its buttons would do nothing. Touch and keyboard change nothing here. */
static void glyph_pads_play(void)
{
    const int was = s_play_host, use = glyph_source();
    int play = was;
    if (use < PAD_MAX_HOST_PORTS && s_host_state[use].connected) play = use;
    else if (!s_host_state[was].connected)
        for (play = PAD_MAX_HOST_PORTS - 1; play > 0 && !s_host_state[play].connected; play--) {}
    if (play == was) return;
    /* No motor stays on in the one put down. */
    s_rumble[was].lo = s_rumble[was].hi = 0;
#if PAD_BACKEND_SDL2
    pad_sdl_rumble_send(was);
#elif PAD_BACKEND_XINPUT
    if (s_host_state[was].connected) pad_windows_rumble((u32)was, 0, 0);
#endif
    __atomic_store_n(&s_play_host, play, __ATOMIC_RELEASE);
    fprintf(stderr, "[glyphs] controller %d plays\n", play);
}

/* After every poll of the backends, before the keyboard stands in for port 0. */
static void glyph_pads_look(uint64_t now)
{
    glyph_pads_init();
    for (int i = 0; i < PAD_MAX_HOST_PORTS; i++) {
        const PadHostState* h = &s_host_state[i];
#if PAD_BACKEND_SDL2
        static SDL_JoystickID seen[PAD_MAX_HOST_PORTS];
        const int other = s_glyph_on[i] && seen[i] != s_sdl_ids[i];
        seen[i] = s_sdl_ids[i];
#else
        const int other = 0;
#endif
        if (s_glyph_on[i] && (!h->connected || other)) { s_glyph_on[i] = 0; glyph_pad_gone(i); }
        if (!h->connected) continue;
        if (!s_glyph_on[i]) { s_glyph_on[i] = 1; glyph_pads_identify(i, now); }
        const int x = h->analog_lx - 128, y = h->analog_ly - 128, u = h->analog_rx - 128, v = h->analog_ry - 128;
        glyph_input(i, h->buttons, x * x + y * y > 64 * 64 || u * u + v * v > 64 * 64, now);
    }
    glyph_pads_play();
    glyph_tick(now);
    own_pads(now);
}
