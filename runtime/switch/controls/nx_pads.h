/* The controllers of the console: which there are, what kind, what is held. */
#pragma once
#include "pad_menu.h"
#ifdef __cplusplus
extern "C" {
#endif
enum { NX_PADS = 9 };                           /* players 1 to 8 and the handheld ones */
enum { NX_PADS_NEW = 1, NX_PADS_LOST = 2 };     /* another one plays; the one that played is gone and none took over */
typedef struct { pad_view pad[NX_PADS]; int count, active; } nx_pads;
void nx_pads_start(void);
int  nx_pads_read(nx_pads* p, int join, uint64_t ms);
void nx_pads_vibrate(const nx_pads* p, float low, float high, uint64_t ms);
#ifdef __cplusplus
}
#endif
