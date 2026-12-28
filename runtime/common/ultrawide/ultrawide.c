/* ultrawide.c -- host side state shared by the backends and the guest hooks. */
#include "ultrawide.h"
#include "ultrawide_state.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Written by the present thread, read by guest threads: each value is one word. */
static uint64_t s_output;          /* width << 32 | height, 0 = not known yet */
static uint64_t s_cutout;
static uint32_t s_guest_aspect;    /* float bits, 0 = the guest is unmodified */

static uint64_t pack(int a, int b) { return (uint64_t)(uint32_t)a << 32 | (uint32_t)b; }

dl_mode ultrawide_mode(void)
{
    static int mode = -1;
    if (mode < 0) mode = (int)dl_mode_parse(getenv("PS3RECOMP_ASPECT_RATIO"));
    return (dl_mode)mode;
}

void ultrawide_set_output(int width, int height)
{
    if (width <= 0 || height <= 0) return;          /* minimized */
    const uint64_t v = pack(width, height);
    if (__atomic_exchange_n(&s_output, v, __ATOMIC_ACQ_REL) == v) return;
    const dl_layout l = ultrawide_layout();
    fprintf(stderr, "[ultrawide] output %dx%d -> aspect %.4f, viewport %dx%d+%d+%d, ui +%.0f per side\n",
            width, height, l.aspect, l.viewport.w, l.viewport.h, l.viewport.x, l.viewport.y, l.ui_extra);
}

void ultrawide_set_cutout(int left, int right)
{
    __atomic_store_n(&s_cutout, pack(left > 0 ? left : 0, right > 0 ? right : 0), __ATOMIC_RELEASE);
}

int ultrawide_output_known(void)
{
    return __atomic_load_n(&s_output, __ATOMIC_ACQUIRE) != 0;
}

dl_layout ultrawide_layout(void)
{
    const uint64_t o = __atomic_load_n(&s_output, __ATOMIC_ACQUIRE);
    const uint64_t c = __atomic_load_n(&s_cutout, __ATOMIC_ACQUIRE);
    return dl_compute((int)(o >> 32), (int)(uint32_t)o, ultrawide_mode(), (int)(c >> 32), (int)(uint32_t)c);
}

int ultrawide_render_width(int height)
{
    return dl_render_width(height, ultrawide_layout().aspect);
}

void ultrawide_set_guest_aspect(float aspect)
{
    uint32_t bits;
    memcpy(&bits, &aspect, 4);
    __atomic_store_n(&s_guest_aspect, bits, __ATOMIC_RELEASE);
}

dl_rect ultrawide_present_rect(int width, int height)
{
    const dl_mode mode = ultrawide_mode();
    const uint32_t bits = __atomic_load_n(&s_guest_aspect, __ATOMIC_ACQUIRE);
    float aspect = DL_REF_ASPECT;
    if (mode != DL_MODE_AUTO) return dl_compute(width, height, mode, 0, 0).viewport;
    if (bits) memcpy(&aspect, &bits, 4);
    return dl_fit(width, height, aspect);
}
