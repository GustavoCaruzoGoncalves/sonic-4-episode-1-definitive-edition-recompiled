/* ultrawide.h -- what the graphics backends and the platform code call.
 * Plain C, callable from any thread. */
#ifndef SONIC4_ULTRAWIDE_H
#define SONIC4_ULTRAWIDE_H

#include "display_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The drawable changed (swapchain created or recreated). Takes effect on the
 * next guest frame; no graphics resource has to be rebuilt for it. */
void ultrawide_set_output(int width, int height);

/* Pixels of the drawable hidden by a cutout or a system bar on each side. */
void ultrawide_set_cutout(int left, int right);

/* Width of the offscreen target for `height`, from the output known so far. */
int ultrawide_render_width(int height);

/* Where the finished frame goes in an output of this size. Uses the aspect the
 * guest is drawing with, so a frame made before a resize is never distorted. */
dl_rect ultrawide_present_rect(int width, int height);

#ifdef __cplusplus
}
#endif
#endif
