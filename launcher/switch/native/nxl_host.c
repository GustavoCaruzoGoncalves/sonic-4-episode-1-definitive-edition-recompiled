/* The console side of the launcher: start and end, screen, controls, keyboard, fonts. */
#include "nxl_host.h"
#include "nxl_glue.h"
#include "nx_devlink.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <switch.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifndef NX_APP_ROOT
#define NX_APP_ROOT "/switch/sonic4-probe"
#endif
#define ROOT NX_APP_ROOT
void __libnx_exit(int code) __attribute__((noreturn));
extern int nx_dev_mode;                              /* nx_posix.c */

/* ---- controls ---------------------------------------------------------------------- */
static PadState s_any, s_hand, s_pad[4];
static volatile u64 s_key_until, s_key_buttons;      /* sent by the PC */
static volatile unsigned s_key_x = 128, s_key_y = 128;
static volatile u64 s_touch_start, s_touch_end;
static volatile float s_touch[4];

/* A single Joy-Con is held on its side, so its stick and its four buttons are turned: the
 * button on the player's right confirms (A) and the lower one goes back (B). */
static u64 pad_on_side(u64 b, int left, int32_t* x, int32_t* y)
{
    static const u64 from[2][4] = {{HidNpadButton_X, HidNpadButton_A, HidNpadButton_B, HidNpadButton_Y},
                                   {HidNpadButton_Down, HidNpadButton_Left, HidNpadButton_Up, HidNpadButton_Right}};
    static const u64 to[4] = {HidNpadButton_A, HidNpadButton_B, HidNpadButton_Y, HidNpadButton_X};
    u64 out = b & (HidNpadButton_Plus | HidNpadButton_Minus);
    for (int i = 0; i < 4; ++i) if (b & from[left][i]) out |= to[i];
    if (b & (HidNpadButton_LeftSL | HidNpadButton_RightSL)) out |= HidNpadButton_L;
    if (b & (HidNpadButton_LeftSR | HidNpadButton_RightSR)) out |= HidNpadButton_R;
    const int32_t rx = *x, ry = *y;
    *x = left ? -ry : ry; *y = left ? rx : -rx;
    return out;
}

/* 1 for a left Joy-Con on its own, 2 for a right one, 0 for anything else. The system may
 * present one as a pair with a half missing. */
static int lone_half(const PadState* p)
{
    const u32 style = padGetStyleSet(p);
    if (style & HidNpadStyleTag_NpadJoyLeft) return 1;
    if (style & HidNpadStyleTag_NpadJoyRight) return 2;
    if (!(style & HidNpadStyleTag_NpadJoyDual)) return 0;
    const int l = (p->attributes & HidNpadAttribute_IsLeftConnected) != 0, right = (p->attributes & HidNpadAttribute_IsRightConnected) != 0;
    return l && !right ? 1 : right && !l ? 2 : 0;
}

/* Any connected controller moves through the launcher, not only player 1. */
static void menu_pad(PadState* p, nxl_input* in)
{
    if (!padIsConnected(p)) return;
    const int single = lone_half(p), left = single == 1;
    u64 held = padGetButtons(p);
    int32_t axes[4];
    for (int i = 0; i < 2; ++i) {
        const HidAnalogStickState s = padGetStickPos(p, i);
        axes[i * 2] = s.x; axes[i * 2 + 1] = s.y;
    }
    if (single) {
        if (!left) { axes[0] = axes[2]; axes[1] = axes[3]; }
        axes[2] = axes[3] = 0;
        held = pad_on_side(held, left, &axes[0], &axes[1]);
    }
    in->held |= held;
    for (int i = 0; i < 4; ++i) if (abs(axes[i]) > abs(in->axes[i])) in->axes[i] = axes[i];
}

int nxl_frame(nxl_input* in)
{
    const int run = appletMainLoop();
    padUpdate(&s_any);
    padUpdate(&s_hand);
    for (int i = 0; i < 4; ++i) padUpdate(&s_pad[i]);
    memset(in, 0, sizeof *in);
    menu_pad(&s_hand, in);
    for (int i = 0; i < 4; ++i) menu_pad(&s_pad[i], in);
    if (armTicksToNs(armGetSystemTick()) < s_key_until) {
        in->held |= s_key_buttons;
        in->axes[0] = ((int)s_key_x - 128) * 256; in->axes[1] = (128 - (int)s_key_y) * 256;
    }
    HidTouchScreenState t = {0};
    if (hidGetTouchScreenStates(&t, 1) && t.count > 0) {
        in->touched = 1;
        in->x = (float)t.touches[0].x / 1280.0f; in->y = (float)t.touches[0].y / 720.0f;
    }
    /* One finger sent by the PC (switch_dev.py touch). */
    const u64 now = armTicksToNs(armGetSystemTick());
    if (now < s_touch_end) {
        const float k = s_touch_end > s_touch_start ? (float)(now - s_touch_start) / (float)(s_touch_end - s_touch_start) : 0.0f;
        in->touched = 1;
        in->x = (s_touch[0] + (s_touch[2] - s_touch[0]) * k) / 1280.0f;
        in->y = (s_touch[1] + (s_touch[3] - s_touch[1]) * k) / 720.0f;
    }
    return run;
}

void nxl_pads(nxl_pad* out, int count)
{
    static const HidNpadIdType id[4] = {HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4};
    for (int i = 0; i < count && i < 4; ++i) {
        /* The first slot is player 1 or the console's own controls, as in the game. */
        PadState* p = i ? &s_pad[i] : &s_any;
        memset(&out[i], 0, sizeof out[i]);
        out[i].connected = padIsConnected(p);
        const u32 style = hidGetNpadStyleSet(id[i]) | (i ? 0 : hidGetNpadStyleSet(HidNpadIdType_Handheld));
        out[i].style = style & HidNpadStyleTag_NpadFullKey ? 1 : style & (HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadHandheld) ? 2 :
                       style & HidNpadStyleTag_NpadJoyLeft ? 3 : style & HidNpadStyleTag_NpadJoyRight ? 4 : 0;
        const int half = lone_half(&s_pad[i]);
        if (half) out[i].style = 2 + half;
        out[i].buttons = padGetButtons(p);
        for (int k = 0; k < 2; ++k) {
            const HidAnalogStickState s = padGetStickPos(p, k);
            out[i].axes[k * 2] = s.x; out[i].axes[k * 2 + 1] = s.y;
        }
    }
}

/* ---- screen ------------------------------------------------------------------------- */
static EGLDisplay s_display;
static EGLSurface s_surface;
static EGLContext s_context;
static char s_renderer[256];

/* On: the console neither dims nor sleeps by itself. Sleep cuts the network. Driven from the PC nobody touches it: always on. */
void nxl_awake(int on) { appletSetMediaPlaybackState(on || nx_dev_mode); }
/* Seconds since the console was switched on. The same in every program, and right without a clock. */
unsigned long long nxl_uptime(void) { return armTicksToNs(armGetSystemTick()) / 1000000000u; }
int nxl_docked(void) { return appletGetOperationMode() == AppletOperationMode_Console; }

int nxl_video_open(void)
{
    static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    static const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    /* Big enough for the television; the crop shows the part in use. */
    nwindowSetDimensions(nwindowGetDefault(), 1920, 1080);
    s_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!s_display || !eglInitialize(s_display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) return 0;
    if (!eglChooseConfig(s_display, want, &config, 1, &count) || !count) return 0;
    s_surface = eglCreateWindowSurface(s_display, config, nwindowGetDefault(), NULL);
    s_context = eglCreateContext(s_display, config, EGL_NO_CONTEXT, version);
    if (!s_surface || !s_context || !eglMakeCurrent(s_display, s_surface, s_surface, s_context)) return 0;
    eglSwapInterval(s_display, 1);
    const char* (*text)(unsigned) = (const char* (*)(unsigned))eglGetProcAddress("glGetString");
    if (text) snprintf(s_renderer, sizeof s_renderer, "%s | %s", text(0x1F01), text(0x1F02));
    fprintf(stderr, "[launcher] OpenGL: %s\n", s_renderer);
    return 1;
}
void* nxl_gl(const char* name) { return (void*)eglGetProcAddress(name); }

void nxl_video_size(int* w, int* h)
{
    static int shown = -1;
    const int docked = nxl_docked();
    *w = docked ? 1920 : 1280; *h = docked ? 1080 : 720;
    if (docked != shown) {
        shown = docked;
        /* OpenGL's origin is the lower left corner, so the picture is at the bottom. */
        nwindowSetCrop(nwindowGetDefault(), 0, 1080 - *h, *w, 1080);
        fprintf(stderr, "[launcher] screen %dx%d\n", *w, *h);
    }
}
void nxl_present(void) { eglSwapBuffers(s_display, s_surface); }
void nxl_video_close(void)
{
    eglMakeCurrent(s_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(s_display, s_context);
    eglDestroySurface(s_display, s_surface);
    eglTerminate(s_display);
}

/* ---- texts, fonts, keyboard ----------------------------------------------------------- */
void nxl_text(int what, char* out, size_t size)
{
    out[0] = 0;
    if (what == 0) {                                 /* language of the console, "pt-BR" */
        u64 code = 0;
        if (R_SUCCEEDED(setInitialize())) {
            if (R_SUCCEEDED(setGetSystemLanguage(&code))) snprintf(out, size, "%.8s", (const char*)&code);
            setExit();
        }
        if (!strcmp(out, "pt")) snprintf(out, size, "pt-PT");
    } else if (what == 1) {
        const u32 v = hosversionGet();
        snprintf(out, size, "Nintendo Switch, Horizon %u.%u.%u%s", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), hosversionIsAtmosphere() ? ", Atmosphere" : "");
    } else if (what == 2) snprintf(out, size, "%s", s_renderer);
}

const void* nxl_font(int which, uint32_t* size)
{
    static const PlSharedFontType type[] = {PlSharedFontType_NintendoExt, PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified,
                                            PlSharedFontType_ExtChineseSimplified, PlSharedFontType_ChineseTraditional, PlSharedFontType_KO};
    PlFontData font;
    if (which < 0 || which >= (int)(sizeof type / sizeof *type) || R_FAILED(plGetSharedFontByType(&font, type[which]))) return NULL;
    *size = font.size;
    return font.address;
}

int nxl_keyboard(const char* header, const char* text, int password, int limit, char* out, size_t size)
{
    SwkbdConfig k;
    if (R_FAILED(swkbdCreate(&k, 0))) return 0;
    if (password) swkbdConfigMakePresetPassword(&k); else swkbdConfigMakePresetDefault(&k);
    swkbdConfigSetHeaderText(&k, header);
    swkbdConfigSetGuideText(&k, header);
    swkbdConfigSetInitialText(&k, text);
    swkbdConfigSetStringLenMax(&k, (u32)limit);
    const Result rc = swkbdShow(&k, out, size);
    swkbdClose(&k);
    fprintf(stderr, "[launcher] keyboard rc=0x%X\n", rc);
    return R_SUCCEEDED(rc);
}

/* ---- the console's users -------------------------------------------------------------- */
static int users_open(void)
{
    return R_SUCCEEDED(accountInitialize(AccountServiceType_Application)) || R_SUCCEEDED(accountInitialize(AccountServiceType_System));
}
#ifdef NXL_TEST_USER
/* A build for automatic tests never asks, because nobody is there to press A. The package
 * script looks for this text and refuses such a build. */
static const char s_test_user[] = "NXL_TEST_USER=" NXL_TEST_USER;
static int test_user(const AccountUid* all, s32 count, AccountUid* uid)
{
    for (s32 i = 0; i < count; i++) {
        AccountProfile profile;
        AccountProfileBase base;
        if (R_FAILED(accountGetProfile(&profile, all[i]))) continue;
        const Result rc = accountProfileGet(&profile, NULL, &base);
        accountProfileClose(&profile);
        if (R_SUCCEEDED(rc) && !strncmp(base.nickname, strchr(s_test_user, '=') + 1, sizeof base.nickname)) { *uid = all[i]; return 1; }
    }
    return 0;
}
#endif
int nxl_user_choose(char* id, size_t size, int* several)
{
    id[0] = 0; *several = 0;
    if (!users_open()) return 0;
    AccountUid all[ACC_USER_LIST_SIZE] = {0}, uid = {0};
    s32 count = 0;
    if (R_FAILED(accountListAllUsers(all, ACC_USER_LIST_SIZE, &count))) count = 0;
    *several = count > 1;
    const char* how = "only one";
#ifdef NXL_TEST_USER
    fprintf(stderr, "[launcher] %s\n", s_test_user);          /* also keeps the text in the program */
    how = test_user(all, count, &uid) ? "the test user" : "the test user is not on this console";
#else
    if (count == 1) uid = all[0];
    else if (R_SUCCEEDED(accountGetPreselectedUser(&uid)) && accountUidIsValid(&uid)) how = "chosen at the start";
    else {
        PselUserSelectionSettings settings;
        memset(&settings, 0, sizeof settings);
        const Result rc = pselShowUserSelector(&uid, &settings);
        how = "asked";
        if (R_FAILED(rc)) { memset(&uid, 0, sizeof uid); fprintf(stderr, "[launcher] user selector rc=0x%X\n", rc); }
    }
#endif
    accountExit();
    const int there = accountUidIsValid(&uid);
    if (there) snprintf(id, size, "%016lx%016lx", uid.uid[0], uid.uid[1]);
    fprintf(stderr, "[launcher] console users: %d, %s: %s\n", (int)count, how, there ? "ok" : "nobody");
    return there;
}
size_t nxl_user(const char* id, char* name, size_t size, void* picture, size_t room)
{
    AccountUid uid = {0};
    AccountProfile profile;
    AccountProfileBase base;
    u32 got = 0;
    name[0] = 0;
    if (sscanf(id, "%16lx%16lx", &uid.uid[0], &uid.uid[1]) != 2 || !users_open()) return 0;
    if (R_SUCCEEDED(accountGetProfile(&profile, uid))) {
        if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base))) snprintf(name, size, "%.*s", (int)sizeof base.nickname, base.nickname);
        if (R_FAILED(accountProfileGetImageSize(&profile, &got)) || got > room || R_FAILED(accountProfileLoadImage(&profile, picture, room, &got))) got = 0;
        accountProfileClose(&profile);
    }
    accountExit();
    return got;
}

int nxl_open_next(const char* path, const char* args)
{
    static char full[600], argv[1200];
    snprintf(full, sizeof full, "sdmc:%s", path);
    snprintf(argv, sizeof argv, "\"%s\" %s%s", full, nx_dev_mode ? "--dev " : "", args);
    if (!envHasNextLoad()) return -1;
    return R_FAILED(envSetNextLoad(full, argv)) ? -1 : 0;
}

/* ---- development link: the same service as in the game --------------------------------- */
static volatile int s_link_stop;
static Thread s_link;
static int dev_key(unsigned buttons, unsigned x, unsigned y, unsigned ms)
{
    /* The PC names PS3 buttons (switch_dev.py key); they become the ones in their place. */
    static const u64 map[16] = {HidNpadButton_Minus, HidNpadButton_StickL, HidNpadButton_StickR, HidNpadButton_Plus, HidNpadButton_Up, HidNpadButton_Right,
        HidNpadButton_Down, HidNpadButton_Left, HidNpadButton_ZL, HidNpadButton_ZR, HidNpadButton_L, HidNpadButton_R, HidNpadButton_X, HidNpadButton_A, HidNpadButton_B, HidNpadButton_Y};
    if (x > 255 || y > 255 || ms > 60000) return -1;
    u64 out = 0;
    for (int i = 0; i < 16; ++i) if (buttons >> i & 1) out |= map[i];
    s_key_buttons = out; s_key_x = x; s_key_y = y;
    s_key_until = armTicksToNs(armGetSystemTick()) + ms * 1000000ull;
    return 0;
}
static int dev_touch(unsigned ms, const float (*path)[4], int fingers)
{
    if (fingers < 1 || ms > 60000) return -1;
    for (int i = 0; i < 4; ++i) s_touch[i] = path[0][i];
    s_touch_start = armTicksToNs(armGetSystemTick());
    s_touch_end = s_touch_start + ms * 1000000ull;
    return 0;
}
static int dev_stop(void) { fprintf(stderr, "[launcher] stopped from the PC\n"); nx_exit(0); }
static int dev_run(const char* path, const char* args) { (void)path; (void)args; return -1; }
/* switch_dev.py waits for a program with this name. */
static const nx_devlink_app s_dev = { "game", ROOT, nx_dev_info, nx_dev_screenshot, nx_log_read, dev_run, dev_stop, dev_key, dev_touch, nx_virtual_pad };
static void dev_thread(void* arg)
{
    (void)arg;
    while (!s_link_stop) {
        if (nx_devlink_open(&s_dev)) while (!s_link_stop && nx_devlink_poll(200) >= 0) {}
        nx_devlink_close();
        svcSleepThread(200000000);
    }
}

/* The console's time zone in the form that Rust's chrono reads. With a clock that was never
 * set, the rule of today counts: Brazil, for one, had summer time in 2000. */
static void time_zone(void)
{
    u64 now = 0;
    TimeCalendarTime date;
    TimeCalendarAdditionalInfo info;
    if (R_FAILED(timeGetCurrentTime(TimeType_Default, &now)) || (now < NXL_BUILT && !(now = NXL_BUILT)) || R_FAILED(timeToCalendarTimeWithMyRule(now, &date, &info))) return;
    const int m = info.offset / 60, a = m < 0 ? -m : m;
    char text[48];
    snprintf(text, sizeof text, "<%c%02d%02d>%c%d:%02d", m < 0 ? '-' : '+', a / 60, a % 60, m < 0 ? '+' : '-', a / 60, a % 60);
    setenv("TZ", text, 1);
}

/* The next program gets this one's heap. A page that is still a stack, or that a service or
 * the graphics processor still uses, would end it with an error of the console. */
static char s_locked[1024];
static size_t locked_heap(void)
{
    if (!envHasHeapOverride()) return 0;
    const u64 from = (u64)envGetHeapOverrideAddr(), to = from + envGetHeapOverrideSize();
    size_t total = 0, n = 0;
    for (u64 at = from; at < to;) {
        MemoryInfo m; u32 page;
        if (R_FAILED(svcQueryMemory(&m, &page, at)) || !m.size) break;
        const u64 end = m.addr + m.size < to ? m.addr + m.size : to;
        if (m.attr || m.perm != Perm_Rw) {
            total += end - at;
            if (n < sizeof s_locked - 80) n += (size_t)snprintf(s_locked + n, sizeof s_locked - n, "  +0x%llX %llu KiB type=0x%X attr=0x%X perm=0x%X\n", (unsigned long long)(at - from), (unsigned long long)(end - at) >> 10, m.type, m.attr, m.perm);
        }
        at = end;
    }
    return total;
}

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) if (!strcmp(argv[i], "--dev")) nx_dev_mode = 1;
    nx_thread_pointer();
    mkdir(ROOT "/game", 0777);
    time_zone();
    nx_log_open(ROOT "/launcher.log");
    const int net = nx_dev_sockets();
    nxl_time_check(net);
    plInitialize(PlServiceType_User);
    padConfigureInput(4, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&s_any);
    for (int i = 1; i < 4; ++i) padInitialize(&s_pad[i], HidNpadIdType_No1 + i);
    padInitialize(&s_pad[0], HidNpadIdType_No1);
    padInitialize(&s_hand, HidNpadIdType_Handheld);
    hidInitializeTouchScreen();
    int linked = 0;
    if (nx_dev_mode && net) linked = R_SUCCEEDED(threadCreate(&s_link, dev_thread, NULL, NULL, 0x10000, 0x2C, 2)) && R_SUCCEEDED(threadStart(&s_link));
    fprintf(stderr, "[launcher] dev=%d link=%d network=%d applet=%d docked=%d\n", nx_dev_mode, linked, net, (int)appletGetAppletType(), nxl_docked());

    const int next = nxl_launcher_main(nx_dev_mode);
    fprintf(stderr, "[launcher] end: %s, threads=%d\n", next ? "another program" : "closed", nxl_threads_all());
    if (!next) nx_exit(0);                           /* does not wait for threads */

    /* The loader unmaps this program and opens the next one in the same process, so
     * nothing of this one may still run. */
    s_link_stop = 1;
    if (linked) { threadWaitForExit(&s_link); threadClose(&s_link); }
    nxl_threads_collect(1);
    for (int i = 0; i < 100 && nxl_threads_all(); ++i) svcSleepThread(20000000);
    plExit();
    if (net) socketExit();
    nx_log_close();
    const size_t locked = locked_heap();
    if (locked) {
        FILE* f = fopen(ROOT "/launcher.log", "a");
        FILE* back = fopen(ROOT "/game/Config/Online/console-user.back", "w");      /* the same user goes on */
        if (back) { fprintf(back, "%llu", nxl_uptime()); fclose(back); }
        if (f) { fprintf(f, "[launcher] %zu KiB of memory still locked: starting again instead of opening the game\n%s", locked >> 10, s_locked); fclose(f); }
        appletRestartProgram(NULL, 0);
        svcExitProcess();
    }
    __libnx_exit(0);                                 /* exit() is nx_exit here, which starts the application again */
}
