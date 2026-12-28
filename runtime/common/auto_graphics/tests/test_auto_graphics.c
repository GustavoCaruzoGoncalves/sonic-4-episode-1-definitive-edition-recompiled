/* The controller against machines made of arithmetic: a frame costs
 * fixed + per_pixel * pixels on the GPU, and a fixed time on the CPU. */
#include "../auto_graphics.h"
#include <math.h>
#include <stdio.h>

static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

typedef struct { double fixed, at1080, cpu; } machine;
static double gpu_of(const machine* m, int h) { return m->fixed + m->at1080 * h * h / (1080.0 * 1080.0); }

static auto_window look(const machine* m, int h)
{
    const double g = gpu_of(m, h), worst = g > m->cpu ? g : m->cpu;
    /* The scene varies by 10 % either way, so frames start to be late a little below the limit. */
    double share = (worst * 1.1 - AUTO_FRAME_MS) / (worst * 0.2);
    share = share < 0 ? 0 : share > 1 ? 1 : share;
    return (auto_window){ 60, (int)(60 * share), g, 0 };
}
static int run(auto_control* c, const machine* m, int seconds, int* changes)
{
    int h = c->height[c->cur];
    for (int i = 0; i < seconds; i++) {
        const auto_window w = look(m, h);
        const int n = auto_control_step(c, &w);
        if (changes) *changes += n != h;
        h = n;
    }
    return h;
}

int main(void)
{
    auto_control c;
    int changes = 0;

    /* A phone that cannot do 1080p settles lower and stays there. */
    const machine phone = { 3.0, 22.0, 9.0 };
    auto_control_init(&c, 1080, 540, 1080, 0.85);
    int h = run(&c, &phone, 120, &changes);
    CHECK(h < 1080 && gpu_of(&phone, h) < AUTO_FRAME_MS * 0.97);
    changes = 0;
    run(&c, &phone, 1800, &changes);
    CHECK(changes <= 12);                       /* half an hour: a few tries upwards, no swinging */

    /* A strong GPU climbs from a low start to the top. */
    const machine pc = { 0.2, 1.5, 4.0 };
    auto_control_init(&c, 720, 540, 2160, 0.85);
    CHECK(run(&c, &pc, 200, NULL) == 2160);

    /* A slow CPU is not helped by fewer pixels: the size stays. */
    const machine cpu = { 1.0, 6.0, 22.0 };
    auto_control_init(&c, 1080, 540, 1080, 0.85);
    CHECK(run(&c, &cpu, 300, NULL) == 1080);

    /* Hot: lower step by step; cool again: back up, slowly. */
    const machine fine = { 1.0, 9.0, 8.0 };
    auto_control_init(&c, 1080, 540, 1080, 0.85);
    c.thermal = AUTO_THERMAL_HOT;
    const int hot = run(&c, &fine, 70, NULL);
    CHECK(hot < 1080);
    c.thermal = AUTO_THERMAL_WARM;
    CHECK(run(&c, &fine, 300, NULL) == hot);    /* warm: never up */
    c.thermal = AUTO_THERMAL_OK;
    CHECK(run(&c, &fine, 1200, NULL) == 1080);

    /* Loading and shader compilation change nothing. */
    auto_control_init(&c, 900, 540, 1080, 0.85);
    for (int i = 0; i < 50; i++) {
        const auto_window w = { 40, 30, 40.0, 1 };
        CHECK(auto_control_step(&c, &w) == 900);
    }

    /* Without GPU times only missed frames count. */
    auto_control_init(&c, 1080, 540, 1080, 0.85);
    auto_window w = { 60, 20, -1.0, 0 };
    auto_control_step(&c, &w);
    CHECK(auto_control_step(&c, &w) == 990);

    /* Limits outside the table, and in the wrong order. */
    auto_control_init(&c, 5000, 600, 768, 0.85);
    CHECK(c.height[c.cur] == 768 && c.height[0] == 600);
    auto_control_init(&c, 100, 900, 700, 0.85);
    CHECK(c.n == 1 && c.height[0] == 900);

    static auto_hist t;
    for (int i = 0; i < 990; i++) auto_hist_add(&t, 16.68);
    for (int i = 0; i < 10; i++) auto_hist_add(&t, 50.0);
    CHECK(fabs(auto_hist_percentile(&t, 0.5) - 16.65) < 0.1);
    CHECK(fabs(auto_hist_percentile(&t, 0.995) - 50.05) < 0.1);
    CHECK(fabs(auto_hist_low_fps(&t, 0.01) - 20.0) < 0.1);

    CHECK(auto_bottleneck(&(auto_evidence){ 0.001, 0.99, 0, 0 }) == AUTO_NONE);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.2, 0.95, 0.1, 0 }) == AUTO_GPU);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.2, 0.4, 0.1, 0 }) == AUTO_CPU);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.2, 0.4, 0.9, 0 }) == AUTO_SHADERS);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.2, 0.4, 0.1, 900 }) == AUTO_MEMORY);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.2, -1, 0.1, 0 }) == AUTO_UNKNOWN);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.99, 0.2, 0, 0, 33.4, 34.3 }) == AUTO_DISPLAY);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.99, 0.2, 0, 0, 33.4, 45.0 }) == AUTO_CPU);
    CHECK(auto_bottleneck(&(auto_evidence){ 0.99, 0.2, 0, 0, 28.1, 29.5 }) == AUTO_CPU);
    puts(bad ? "auto_graphics: FAILED" : "auto_graphics: ok");
    return bad != 0;
}
