#include "display_clock.h"

void display_clock_edge(display_clock* c, uint64_t now)
{
    const uint64_t gap = now - c->seen_ns;
    const uint64_t before = c->seen_ns;
    if (before && now <= before) return;
    c->seen_ns = now;
    if (!before || gap > 200000000ull) {        /* the first one, or the app was away */
        *c = (display_clock){ .seen_ns = now, .base_ns = now, .count = c->count + 1, .period_ns = c->period_ns };
        return;
    }
    if (c->period_ns == 0) {                    /* 40 to 250 Hz */
        if (gap < 4000000ull || gap > 25000000ull) { c->good = 0; return; }
        if (!c->good++) { c->base_ns = before; c->count = 0; }
        c->count++;
        if (c->good >= 16) { c->period_ns = (double)(now - c->base_ns) / (double)c->count; c->base_ns = now; }
        return;
    }
    const uint64_t steps = (uint64_t)((double)(now - c->base_ns) / c->period_ns + 0.5);
    if (!steps) return;
    const double error = (double)(now - c->base_ns) - (double)steps * c->period_ns;
    if (error > c->period_ns / 5 || error < -c->period_ns / 5) {
        /* One late report says nothing; many are another refresh rate. */
        if ((c->bad += 2) >= 24) *c = (display_clock){ .seen_ns = now, .count = c->count };
        return;
    }
    if (c->bad) c->bad--;
    c->count += steps;
    c->base_ns += (uint64_t)((double)steps * c->period_ns + error / 8);
    c->period_ns += error / (double)steps / 256;
}

uint64_t display_clock_next(const display_clock* c, uint64_t now, uint64_t want)
{
    if (c->period_ns == 0 || !want || now > c->seen_ns + 500000000ull) return 0;
    const uint64_t each = (uint64_t)((double)want / c->period_ns + 0.5);
    const double period = c->period_ns * (double)each, off = period - (double)want;
    if (!each || off > want * 0.01 || off < want * -0.01) return 0;
    /* A frame that came late keeps its place: the next one goes back to the grid. One that is
     * nearly there already is not followed by another at once. */
    const double origin = (double)c->base_ns - (double)(c->count % each) * c->period_ns + (double)DISPLAY_CLOCK_LEAD_NS;
    const double at = (double)now + period / 4 - origin;
    int64_t k = (int64_t)(at / period);
    if (at > (double)k * period) k++;
    return (uint64_t)(origin + (double)k * period);
}

#if defined(__SWITCH__) || defined(__ANDROID__)
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
static display_clock s_screen;
static int s_started;

static void screen_edge(uint64_t now)
{
    pthread_mutex_lock(&s_mu);
    const int known = s_screen.period_ns != 0;
    display_clock_edge(&s_screen, now);
    const double period = s_screen.period_ns;
    pthread_mutex_unlock(&s_mu);
    if (!known && period != 0) fprintf(stderr, "[frame-timing] the screen refreshes at %.3f Hz\n", 1e9 / period);
}

#ifdef __SWITCH__
#include <switch.h>
/* The program's window has the display open, and opening it a second time is refused. */
static ViDisplay nx_display;
Result __real_viOpenDisplay(const char* name, ViDisplay* display);
Result __wrap_viOpenDisplay(const char* name, ViDisplay* display)
{
    const Result r = __real_viOpenDisplay(name, display);
    if (R_SUCCEEDED(r)) nx_display = *display;
    return r;
}
static void* screen_thread(void* arg)
{
    (void)arg;
    Event refresh;
    const Result r = nx_display.initialized ? viGetDisplayVsyncEvent(&nx_display, &refresh) : 1;
    fprintf(stderr, "[frame-timing] refreshes of the screen: 0x%x\n", r);
    if (R_FAILED(r)) return NULL;
    for (;;)
        if (R_SUCCEEDED(eventWait(&refresh, 100000000ull))) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); screen_edge((uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec); }
}
#else
#include <android/choreographer.h>
#include <android/looper.h>
static void screen_frame(long when, void* user)
{
    screen_edge((uint64_t)when);
    AChoreographer_postFrameCallback((AChoreographer*)user, screen_frame, user);
}
static void* screen_thread(void* arg)
{
    (void)arg;
    ALooper_prepare(0);
    AChoreographer* const c = AChoreographer_getInstance();
    if (!c) return NULL;
    AChoreographer_postFrameCallback(c, screen_frame, c);
    for (;;) ALooper_pollOnce(-1, NULL, NULL, NULL);
}
#endif

void display_clock_start(void)
{
    const char* e = getenv("PS3RECOMP_DISPLAY_LOCK");
    pthread_t thread;
    if (s_started) return;
    s_started = e && *e == '0' ? 1 : 2;
    if (!pthread_create(&thread, NULL, screen_thread, NULL)) pthread_detach(thread);
}

uint64_t display_clock_slot(uint64_t now, uint64_t want)
{
    if (s_started != 2) return 0;
    pthread_mutex_lock(&s_mu);
    const uint64_t at = display_clock_next(&s_screen, now, want);
    pthread_mutex_unlock(&s_mu);
    return at;
}

uint64_t display_clock_last(uint64_t* count)
{
    pthread_mutex_lock(&s_mu);
    const uint64_t at = s_screen.period_ns != 0 ? s_screen.base_ns : 0;
    *count = s_screen.count;
    pthread_mutex_unlock(&s_mu);
    return at;
}
#else
void display_clock_start(void) {}
uint64_t display_clock_slot(uint64_t now, uint64_t want) { (void)now; (void)want; return 0; }
uint64_t display_clock_last(uint64_t* count) { *count = 0; return 0; }
#endif
