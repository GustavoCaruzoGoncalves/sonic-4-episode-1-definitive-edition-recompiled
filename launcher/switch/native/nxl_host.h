/* What the launcher's Rust side needs from the console (nxl_host.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct { int connected, style; uint64_t buttons; int32_t axes[4]; } nxl_pad;   /* platform/switch.rs */
typedef struct { uint64_t held; int32_t axes[4]; int touched; float x, y; } nxl_input; /* x, y: 0..1 */

int   nxl_frame(nxl_input* in);                       /* 0: the console asks the program to end */
void  nxl_pads(nxl_pad* out, int count);
void  nxl_text(int what, char* out, size_t size);
int   nxl_docked(void);
int   nxl_video_open(void);                           /* EGL with OpenGL ES 3 */
void* nxl_gl(const char* name);
void  nxl_video_size(int* w, int* h);                 /* follows the dock */
void  nxl_present(void);
void  nxl_video_close(void);
const void* nxl_font(int which, uint32_t* size);      /* the console's shared fonts */
int   nxl_keyboard(const char* header, const char* text, int password, int limit, char* out, size_t size);
/* The console's user who plays, 32 hex digits. The console asks when there are several. 0: nobody. */
int   nxl_user_choose(char* id, size_t size, int* several);
/* Their name, and their picture as a JPEG. Answers its size, 0 without one. */
size_t nxl_user(const char* id, char* name, size_t size, void* picture, size_t room);
int   nxl_open_next(const char* path, const char* args);  /* 0: accepted */
int   nxl_threads(void);                              /* Rust threads still alive */
void  nxl_threads_collect(int all);                   /* gives back the stacks of those that ended */
int   nxl_threads_all(void);                          /* with those of the libraries */
void  nxl_time_check(int network);                    /* glc_abi.c */
int   nxl_launcher_main(int dev);                     /* Rust */
