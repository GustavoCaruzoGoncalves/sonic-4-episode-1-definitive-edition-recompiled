/* The part of auto_graphics.h that is only arithmetic. */
#include "auto_graphics.h"

/* Steps are wide enough to matter (about a fifth of the pixels) and few, because
 * each change costs a frame. */
static const int kHeights[] = { 480, 540, 600, 660, 720, 810, 900, 990, 1080, 1440, 2160 };

#define HOLD_FIRST 15       /* calm windows before the first try upwards */
#define HOLD_MAX   600
#define TRY_LENGTH 20       /* a rise that fails this soon was a mistake */

static double pixels(int h) { return (double)h * h; }

void auto_control_init(auto_control* c, int start, int min, int max, double load)
{
    *c = (auto_control){ .load = load < 0.3 ? 0.3 : load > 0.98 ? 0.98 : load, .hold = HOLD_FIRST,
                         .since_raise = 1 << 20 };
    if (min < kHeights[0]) min = kHeights[0];
    if (max < min) max = min;
    if (start < min) start = min;
    if (start > max) start = max;
    /* The limits are levels too, when they are not in the table. */
    c->height[c->n++] = min;
    for (unsigned i = 0; i < sizeof kHeights / sizeof *kHeights; i++)
        if (kHeights[i] > min && kHeights[i] < max && c->n < AUTO_LEVELS_MAX - 1) c->height[c->n++] = kHeights[i];
    if (max > min) c->height[c->n++] = max;
    c->ceiling = c->n - 1;
    while (c->cur + 1 < c->n && c->height[c->cur + 1] <= start) c->cur++;
}

static void go_down(auto_control* c, int to)
{
    if (to < 0) to = 0;
    if (to >= c->cur) return;
    if (c->since_raise < TRY_LENGTH) c->hold = c->hold * 2 > HOLD_MAX ? HOLD_MAX : c->hold * 2;
    c->cur = to;
    c->pressed = c->calm = 0;
}

int auto_control_step(auto_control* c, const auto_window* w)
{
    c->since_heat++;
    if (c->thermal == AUTO_THERMAL_HOT) {
        /* One level cooler, and another every half minute while it lasts. */
        if (c->since_heat >= 30) {
            c->since_heat = 0;
            c->ceiling = c->cur > 0 ? c->cur - 1 : 0;
        }
    } else if (c->thermal == AUTO_THERMAL_OK && c->ceiling < c->n - 1 && c->since_heat >= 120) {
        c->since_heat = 0;
        c->ceiling++;
    }
    if (c->cur > c->ceiling) go_down(c, c->ceiling);

    if (w->disturbed || w->frames < 10) return c->height[c->cur];
    if (c->since_raise < 1 << 20) c->since_raise++;

    const double late = (double)w->late / w->frames;
    const double load = w->gpu_ms / AUTO_FRAME_MS;
    const int timed = w->gpu_ms >= 0.0;

    /* Phones slow the GPU down when it has little to do, so a long GPU time alone
     * says nothing: frames must be missed as well, unless it nearly fills the frame.
     * Missed frames with an idle GPU are not its fault, and fewer pixels would not help. */
    const int press = timed ? (load > 0.97 || (late > 0.04 && load > c->load) || (late > 0.15 && load > 0.8 * c->load))
                            : late > 0.10;
    if (press) {
        c->calm = 0;
        c->pressed++;
        if (c->pressed >= 2 || late > 0.5) {
            int to = c->cur - 1;
            /* Far too slow: go straight to the size that should fit. */
            if (timed && load > 1.1)
                while (to > 0 && load * pixels(c->height[to]) / pixels(c->height[c->cur]) > c->load) to--;
            go_down(c, to);
        }
        return c->height[c->cur];
    }
    if (c->pressed) c->pressed--;
    if (late > 0.02) { c->calm = 0; return c->height[c->cur]; }
    c->calm++;
    if (c->cur >= c->ceiling || c->thermal != AUTO_THERMAL_OK) return c->height[c->cur];
    /* With room by the numbers, go up after `hold`. Without it, the clock may just
     * be low: try far less often. A try that fails doubles the wait. */
    const double next = load * pixels(c->height[c->cur + 1]) / pixels(c->height[c->cur]);
    const int wait = timed && next < c->load ? c->hold : timed && next < 1.15 ? c->hold * 4 : 1 << 30;
    if (c->calm >= wait || (!timed && c->calm >= c->hold * 4)) {
        c->cur++;
        c->calm = 0;
        c->since_raise = 0;
    }
    return c->height[c->cur];
}

void auto_hist_add(auto_hist* h, double ms)
{
    int b = (int)(ms * 10.0);
    if (b < 0) b = 0;
    if (b >= AUTO_BINS) b = AUTO_BINS - 1;
    h->bin[b]++;
    h->n++;
    h->sum += ms;
    if (ms > h->max) h->max = ms;
}

double auto_hist_percentile(const auto_hist* h, double p)
{
    if (!h->n) return 0.0;
    unsigned want = (unsigned)(p * h->n), seen = 0;
    if (want >= h->n) want = h->n - 1;
    for (int b = 0; b < AUTO_BINS - 1; b++)
        if ((seen += h->bin[b]) > want) return (b + 0.5) / 10.0;
    return h->max;
}

double auto_hist_low_fps(const auto_hist* h, double worst)
{
    if (!h->n) return 0.0;
    unsigned want = (unsigned)(worst * h->n), left;
    double sum = 0.0;
    if (!want) want = 1;
    left = want;
    for (int b = AUTO_BINS - 1; b >= 0 && left; b--) {
        const unsigned k = h->bin[b] < left ? h->bin[b] : left;
        sum += k * (b == AUTO_BINS - 1 ? h->max : (b + 0.5) / 10.0);
        left -= k;
    }
    return 1000.0 * want / sum;
}

int auto_bottleneck(const auto_evidence* e)
{
    if (e->late_share < 0.01) return AUTO_NONE;
    if (e->shader_share > 0.5) return AUTO_SHADERS;
    if (e->gpu_load > 0.85) return AUTO_GPU;
    if (e->fault_rate > 200.0) return AUTO_MEMORY;
    /* Every frame as long as two or three of 60 Hz: something waits for the next refresh. */
    const int n = (int)(e->p50_ms / AUTO_FRAME_MS + 0.5);
    const double off = e->p50_ms - n * AUTO_FRAME_MS;
    if (e->late_share > 0.9 && n >= 2 && off < 0.5 && off > -0.5 && e->p95_ms < e->p50_ms * 1.06) return AUTO_DISPLAY;
    if (e->gpu_load < 0.0) return AUTO_UNKNOWN;
    return AUTO_CPU;
}

const char* auto_bottleneck_name(int which)
{
    static const char* const n[] = { "none", "gpu", "cpu", "memory", "shaders", "unknown", "display" };
    return which >= 0 && which < 7 ? n[which] : "unknown";
}
