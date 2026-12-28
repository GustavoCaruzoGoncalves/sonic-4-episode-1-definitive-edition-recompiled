// The game writes each command although most of them set what is already set. Here the functions of its
// graphics library that write constants, vertex programs and render state return early in that case.
// NX_SKIP=0 turns it off, and so does PS3RECOMP_SUBCHANNEL_OBJECTS=0. Everything is forgotten at each frame, at a change of command context, and when a
// function that writes the same registers another way runs, so a missed writer can last one frame at most.
// Only the drawing thread writes commands; nothing here is meant for two threads.
#pragma once
#include <stdint.h>
#include <string.h>
extern "C" uint8_t* vm_base;
extern "C" unsigned cellGcm_flip_request_count(void);
struct nx_skip_state_t {
    uint8_t c[512][16]; uint64_t known[8];                          // vertex constants
    uint32_t program, program_size;                                  // guest address of the last one, 0 none
    struct { uint32_t ctx, global; uint64_t object; uint8_t material[40]; bool ok; } rs;
    uint32_t frame, ctx, epoch;
};
extern nx_skip_state_t nx_skip;
extern int nx_skip_on;
extern uint64_t nx_skip_seen[6], nx_skip_done[6];                    // matrix, array, vector, program, pixel constant, render state
void nx_skip_forget(void);
void nx_skip_forget_state(void);
bool nx_skip_program(uint32_t object);
bool nx_skip_pixel(uint32_t program, uint32_t entry, uint32_t value);
bool nx_skip_render_state(uint32_t object, uint32_t material);
static inline uint32_t nx_skip_be(uint32_t a) { uint32_t v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); }
static inline void nx_skip_begin(void)
{
    uint32_t ctx; memcpy(&ctx, vm_base + 0x460418u, 4);
    const uint32_t frame = cellGcm_flip_request_count();
    if (__builtin_expect(frame != nx_skip.frame || ctx != nx_skip.ctx, 0)) { nx_skip_forget(); nx_skip.frame = frame; nx_skip.ctx = ctx; }
}
static inline bool nx_skip_known(uint32_t s, uint32_t n) { for (uint32_t i = s; i < s + n; i++) if (!(nx_skip.known[i >> 6] >> (i & 63) & 1)) return false; return true; }
static inline void nx_skip_know(uint32_t s, uint32_t n) { for (uint32_t i = s; i < s + n; i++) nx_skip.known[i >> 6] |= 1ull << (i & 63); }
// n constants from slot s, at guest address src: true when they are in place
static inline bool nx_skip_constants(int kind, uint32_t s, uint32_t src, uint32_t n)
{
    if (!nx_skip_on) return false;
    nx_skip_begin(); nx_skip_seen[kind]++;
    if (!n || s >= 512 || n > 512 - s) { nx_skip_forget(); return false; }
    const uint8_t* p = vm_base + src;
    if (nx_skip_known(s, n) && !memcmp(nx_skip.c[s], p, 16u * n)) { nx_skip_done[kind]++; return true; }
    memcpy(nx_skip.c[s], p, 16u * n); nx_skip_know(s, n);
    return false;
}
