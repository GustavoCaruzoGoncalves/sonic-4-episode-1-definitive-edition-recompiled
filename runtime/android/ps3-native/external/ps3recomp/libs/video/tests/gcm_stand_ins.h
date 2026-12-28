/* Stand-ins for what the walker reaches outside this file, weak so that a test can have its own.
 * Which of them a platform's copy of cellGcmSys.c needs differs. */
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define STAND_IN __attribute__((weak))
extern uint8_t* vm_base;
STAND_IN int rsx_draw_engine_tile_transition(uint32_t index, const CellGcmTileInfo* previous, const CellGcmTileInfo* next, uint32_t at, uint32_t size)
{ (void)index; (void)previous; (void)next; (void)at; (void)size; return 0; }
STAND_IN int rsx_draw_engine_submit_and_wait(void) { return 0; }
STAND_IN int ps3_native_gpu_protect(uint32_t a, uint32_t b, uint32_t c) { (void)a; (void)b; (void)c; return 0; }
STAND_IN int ps3_native_guest_range_backed(uint32_t a, uint32_t n) { (void)a; (void)n; return 1; }
STAND_IN void ppu_write_coherent(uint32_t a, const void* from, uint32_t n) { memcpy(vm_base + a, from, n); }
STAND_IN void ps3_native_stop(void) { abort(); }
STAND_IN uint64_t ppu_timebase_now(void) { return 0; }
STAND_IN int rsx_display_queue(uint32_t a, uint32_t b) { (void)a; (void)b; return 0; }
STAND_IN int rsx_display_completed(uint32_t a, uint32_t b, uint64_t c) { (void)a; (void)b; (void)c; return 0; }
STAND_IN int rsx_set_conditional_render(rsx_state* state, uint32_t mode, uint32_t report) { (void)state; (void)mode; (void)report; return 0; }
STAND_IN void rsx_zcull_reset(void) {}
STAND_IN int rsx_drain_prof_on(void) { return 0; }
STAND_IN void rsx_drain_prof_add(int bucket, uint64_t us) { (void)bucket; (void)us; }
STAND_IN uint64_t rsx_prep_now_us(void) { return 0; }
