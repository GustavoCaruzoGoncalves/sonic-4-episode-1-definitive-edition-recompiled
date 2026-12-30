/* cc -I. -I../glyphs -I../quick_menu -I../perf_overlay test_host_pads.c pad_map.c ../quick_menu/quick_menu.c ../glyphs/glyph*.c -lm && ./a.out */
/* The table on a PC: usual settings change nothing; a custom one does. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
typedef uint16_t u16; typedef uint8_t u8;
#define PAD_MAX_HOST_PORTS 4
#define PAD_BACKEND_SDL2 1
enum { CELL_PAD_CTRL_SELECT=1, CELL_PAD_CTRL_START=8, CELL_PAD_CTRL_UP=16, CELL_PAD_CTRL_RIGHT=32, CELL_PAD_CTRL_DOWN=64, CELL_PAD_CTRL_LEFT=128, CELL_PAD_CTRL_L2=1<<8, CELL_PAD_CTRL_R2=1<<9, CELL_PAD_CTRL_L1=1<<10, CELL_PAD_CTRL_R1=1<<11, CELL_PAD_CTRL_TRIANGLE=1<<12, CELL_PAD_CTRL_CIRCLE=1<<13, CELL_PAD_CTRL_CROSS=1<<14, CELL_PAD_CTRL_SQUARE=1<<15 };
typedef struct { int connected; u16 buttons; u8 analog_lx, analog_ly, analog_rx, analog_ry, trigger_l2, trigger_r2, press_right, press_left, press_up, press_down, press_triangle, press_circle, press_cross, press_square, press_l1, press_r1; } PadHostState;
static PadHostState s_host_state[4]; static u8 s_glyph_on[4]; static int s_pad_vibration = 100;
volatile unsigned sonic4_stage_steps;
static unsigned pad_host(unsigned p) { return p; }
#include "glyphs.h"
#include "host_pads.h"
void quick_menu_start(void) {}
int perf_overlay_toggle(void) { return 0; }
void ps3_host_quit(const char* why) { (void)why; }
static void conf(const char* t) { FILE* f = fopen("controls.conf","w"); fputs(t,f); fclose(f); }
int main(void) {
    setenv("SONIC4_GLYPHS_CONF","./glyphs.conf",1);
    pad_profile p; pad_profile_defaults(&p, PAD_OTHER);
    for (int b=0;b<16;b++) for (int x=0;x<256;x++) { PadHostState h={.connected=1,.buttons=(u16)(1u<<b),.analog_lx=(u8)x,.analog_ly=(u8)(255-x),.analog_rx=128,.analog_ry=128}; own_pads_apply(&p,&h);
        assert(h.buttons==(1u<<b)); assert(abs(h.analog_lx-x)<=1 && abs(h.analog_ly-(255-x))<=1); }
    remove("controls.conf"); own_pads(1000); assert(!s_own.on);
    conf("[other]\npreset=custom\njump=A,\nback=B,\nvibration=50\n"); own_pads(1600); assert(s_own.on && s_pad_vibration==50);
    s_host_state[0]=(PadHostState){.connected=1,.buttons=CELL_PAD_CTRL_CIRCLE,.analog_lx=128,.analog_ly=128,.analog_rx=128,.analog_ry=128};
    own_pads(1610); assert(s_host_state[0].buttons==CELL_PAD_CTRL_CROSS && s_host_state[0].press_cross==255);
    s_glyph_on[0]=1; sonic4_stage_steps=5; own_pads_lost(2000); s_glyph_on[0]=0; s_host_state[0].buttons=0; own_pads_lost(2010); assert(s_host_state[0].buttons==CELL_PAD_CTRL_START);
    s_host_state[0].buttons=0; own_pads_lost(2200); assert(!s_host_state[0].buttons);
    puts("host_pads: all good"); return 0; }
