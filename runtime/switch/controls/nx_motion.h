/* The sensors of the controller that plays, for runtime/common/motion. */
#pragma once
#include "nx_pads.h"
#ifdef __cplusplus
extern "C" {
#endif
/* From the input thread, after nx_pads_read. upright: a single Joy-Con held upright. */
void nx_motion_read(const nx_pads* p, int upright, int focus, uint64_t ms);
#ifdef __cplusplus
}
#endif
