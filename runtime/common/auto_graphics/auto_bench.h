/* auto_bench.h -- the act the benchmark plays, PS3RECOMP_AUTO_BENCH=<file>:
 *   clock <guest address, hex>            the act's clock, in frames
 *   <clock> <buttons, hex> lx ly rx ry    held from then on */
#ifndef SONIC4_AUTO_BENCH_H
#define SONIC4_AUTO_BENCH_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Length of the benchmark; 0 when there is none. The renderer asks first. */
unsigned auto_bench_frames(void);
/* 0 until the act begins. */
unsigned auto_bench_clock(void);
/* What port 0 holds now. Returns 0, changing nothing, without a benchmark. */
int auto_bench_pad(unsigned step, uint16_t* buttons, uint8_t stick[4]);
#ifdef __cplusplus
}
#endif
#endif
