/* Settings, layout, statistics and shortcut of the performance overlay. The
 * module is included whole, to reach the parts that are not public. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../perf_panel.c"
#include "../perf_metrics.c"
#undef percent
#include "../perf_overlay.c"
#include <assert.h>

unsigned frame_clock_present_fps(void) { return 60; }

static void settings(void)
{
    perf_settings s, d;
    perf_settings_default(&d);
    assert(!d.enabled && d.corner == PERF_TOP_RIGHT && d.key == PERF_KEY_F1 + 2 && d.mods == PERF_MOD_SHIFT);
    perf_settings_parse(&s, "");
    assert(!memcmp(&s, &d, sizeof s));
    perf_settings_parse(&s, "enabled = 1\r\n# note\nposition=bottom-left\n layout = compact\nscale = 9\nopacity = -1\n"
                            "metrics = fps, vram,nonsense\nhotkey = ctrl+Shift+P\ncolor_cpu = #102030\nunknown = 3\ngarbage");
    assert(s.enabled && s.corner == PERF_BOTTOM_LEFT && s.layout == PERF_LAYOUT_COMPACT);
    assert(s.scale == 2.0f && s.opacity == 0.0f && s.metrics == (PERF_M_FPS | PERF_M_VRAM));
    assert(s.key == 'P' && s.mods == (PERF_MOD_CTRL | PERF_MOD_SHIFT) && s.color_cpu == 0x102030);
    perf_settings_parse(&s, "scale = nan\nposition = middle\nhotkey = none\ncolor_gpu = red");
    assert(s.scale == d.scale && s.corner == d.corner && s.key == PERF_KEY_NONE && s.color_gpu == d.color_gpu);
}

/* The panel must not change size with the numbers, or it would jump about. */
static void panel_size(void)
{
    static const int sizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 3440, 1440 }, { 3840, 2160 }, { 1024, 768 }, { 854, 480 } };
    size_t i;
    int k, l;
    for (i = 0; i < sizeof sizes / sizeof *sizes; i++) for (l = 0; l < 2; l++) {
        perf_settings s;
        perf_values a, b;
        int w, h, w2, h2;
        float px;
        uint8_t* p;
        perf_settings_default(&s);
        s.layout = l;
        memset(&a, 0, sizeof a);
        a.fps = 4; a.frame_ms = 250; a.fps_min = a.fps_avg = a.fps_max = 1; a.target_ms = 16.7f;
        a.output_w = a.render_w = sizes[i][0]; a.output_h = a.render_h = sizes[i][1]; a.fps_limit = 60; a.refresh_hz = 60;
        a.battery_c = PERF_NA;
        b = a;
        b.fps = b.fps_max = b.fps_avg = b.fps_min = 999; b.frame_ms = 1; b.cpu = b.gpu = 100; b.cpu_c = b.gpu_c = 99;
        b.ram_mb = b.vram_mb = 7999; b.graph_count = PERF_GRAPH_FRAMES;
        for (k = 0; k < PERF_GRAPH_FRAMES; k++) b.graph[k] = (float)(k * 40);
        px = perf_panel_text_px(&s, sizes[i][0], sizes[i][1], 0);
        perf_panel_measure(&s, &a, px, sizes[i][0] - 20, &w, &h);
        perf_panel_measure(&s, &b, px, sizes[i][0] - 20, &w2, &h2);
        assert(w == w2 && h == h2 && w > 0 && w <= sizes[i][0] - 20 && h < sizes[i][1] * 3 / 4);
        p = (uint8_t*)calloc((size_t)w * h + 1, 4);
        memset(p + (size_t)w * h * 4, 0xA5, 4);
        perf_panel_draw(&s, &b, px, sizes[i][0] - 20, p, w, h);
        assert(p[(size_t)w * h * 4] == 0xA5);
        for (k = 0; k < w * h; k++) assert(p[k * 4] <= p[k * 4 + 3] && p[k * 4 + 1] <= p[k * 4 + 3] && p[k * 4 + 2] <= p[k * 4 + 3]);
        free(p);
        s.metrics = 0;
        perf_panel_measure(&s, &a, px, sizes[i][0] - 20, &w, &h);
        assert(w == 0 || h == 0);
    }
}

static void add_frames(int n, uint32_t us)
{
    while (n--) { s_last_present = now_ns() - us * 1000ull; perf_overlay_presented(); }
}

static void statistics(void)
{
    static perf_values v;
    frame_statistics(&v);
    assert(v.fps == PERF_PENDING && v.fps_min == PERF_PENDING);       /* not zero */
    s_last_present = now_ns();
    add_frames(300, 10000);          /* 3 s at 100 FPS */
    add_frames(40, 50000);           /* 2 s at 20 FPS */
    frame_statistics(&v);
    assert(fabsf(v.fps - 20) < 1 && fabsf(v.frame_ms - 50) < 1);
    assert(fabsf(v.fps_max - 100) < 2 && fabsf(v.fps_min - 20) < 1 && fabsf(v.fps_avg - 68) < 2);
    add_frames(1, 3000000);          /* a pause is not a slow frame */
    frame_statistics(&v);
    assert(fabsf(v.fps_min - 20) < 1);
    add_frames(3000, 1000);
    frame_statistics(&v);
    frame_graph_copy(&v);
    assert(fabsf(v.fps - 1000) < 40 && v.graph_count == PERF_GRAPH_FRAMES);
}

/* The settings file is the state: toggling keeps the launcher's other lines. */
static void toggling(void)
{
    static const char file[] = "test_perf_overlay.conf";
    char text[256];
    size_t n;
    FILE* f = fopen(file, "w");
    int i;
    fputs("enabled = 0\nposition = top-left\nhotkey = F8\n", f);
    fclose(f);
#ifdef _WIN32
    SetEnvironmentVariableA("PS3RECOMP_OVERLAY_CONFIG", file);
#else
    setenv("PS3RECOMP_OVERLAY_CONFIG", file, 1);
#endif
    perf_overlay_start();
    assert(!perf_overlay_visible());
    assert(!perf_overlay_key(PERF_KEY_F1 + 7, PERF_MOD_CTRL) && !perf_overlay_visible());
    assert(perf_overlay_key(PERF_KEY_F1 + 7, 0) && perf_overlay_visible());
    for (i = 0; i < 100; i++) {
        LOCK(); WAIT(20); UNLOCK();
        f = fopen(file, "r"); n = f ? fread(text, 1, 255, f) : 0; text[n] = 0;
        if (f) fclose(f);
        if (!strcmp(text, "enabled = 1\nposition = top-left\nhotkey = F8\n")) break;
    }
    assert(i < 100);
    f = fopen(file, "w");            /* the launcher switches it off */
    fputs("enabled = 0\nposition = bottom-right\n", f);
    fclose(f);
    for (i = 0; i < 150 && perf_overlay_visible(); i++) { LOCK(); WAIT(20); UNLOCK(); }
    assert(!perf_overlay_visible());
    remove(file);
}

int main(void)
{
    settings();
    panel_size();
    statistics();
    toggling();
    puts("perf overlay: ok");
    return 0;
}
