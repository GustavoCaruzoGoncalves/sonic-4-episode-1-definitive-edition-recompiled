/* ultrawide_state.h -- internal: between ultrawide.c and guest_hooks.cpp. */
#ifndef SONIC4_ULTRAWIDE_STATE_H
#define SONIC4_ULTRAWIDE_STATE_H

#include "display_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

dl_mode   ultrawide_mode(void);
int       ultrawide_output_known(void);
dl_layout ultrawide_layout(void);
/* The aspect the guest's projections now use; what the presenter must show. */
void      ultrawide_set_guest_aspect(float aspect);

#ifdef __cplusplus
}
#endif
#endif
