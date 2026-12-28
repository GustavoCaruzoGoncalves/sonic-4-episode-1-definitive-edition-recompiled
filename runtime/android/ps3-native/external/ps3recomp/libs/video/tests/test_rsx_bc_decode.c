/* rsx_bc_decode_rgba8 against rsx_bc_decode_scalar on random blocks, and both
 * timed. Build for the phone with the NDK's clang and run it there. */
#include "../rsx_bc_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec * 1e-6; }
int main(void)
{
    enum { N = 1024 };
    static u8 src[N * N], a[N * N * 4], b[N * N * 4];
    srand(1);
    for (int round = 0; round < 8; round++) {
        for (u32 i = 0; i < sizeof src; i++) src[i] = (u8)(rand() >> 7);
        if (round & 1) for (u32 i = 0; i + 16 <= sizeof src; i += 16) { src[i + 1] = src[i]; src[i + 8] = src[i + 10]; src[i + 9] = src[i + 11]; }
        for (u8 mode = 1; mode <= 3; mode++) {
            const u32 size = mode == 1 ? 8 : 16;
            static const u32 dim[][2] = { { N, N }, { 64, 4 }, { 4, 256 }, { 2, 2 }, { 1, 1 }, { 30, 18 } };
            for (u32 d = 0; d < sizeof dim / sizeof *dim; d++) {
                const u32 w = dim[d][0], h = dim[d][1];
                memset(a, 7, sizeof a); memset(b, 7, sizeof b);
                const double t0 = now(); rsx_bc_decode_scalar(mode, w, h, src, (w + 3) / 4 * size, a);
                const double t1 = now(); const u32 got = rsx_bc_decode_rgba8(mode, w, h, src, (w + 3) / 4 * size, b);
                const double t2 = now();
                u32 all = 0xFFFFFFFFu;
                for (u32 i = 0; i < w * h; i++) { u32 v; memcpy(&v, a + i * 4u, 4); all &= v; }
                if (got != all || memcmp(a, b, sizeof a)) { printf("BC%u %ux%u differs\n", mode, w, h); return 1; }
                if (round == 7 && !d) printf("BC%u 1024x1024: %.2f ms -> %.2f ms\n", mode, t1 - t0, t2 - t1);
            }
        }
    }
    puts("ok");
    return 0;
}
