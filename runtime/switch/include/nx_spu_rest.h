/* Voices at rest. The game's sound program (CRI Sound Renderer, one image) walks its whole
 * array of voices every 128 samples, 375 times a second. For each one it fetches a header of
 * 112 bytes, runs the voice's state machine and stores the header back. Nearly all of them are
 * silent, and for those the walk stores the bytes it fetched. spu_rest.py puts nx_rest() at the
 * head of that loop (local store 0x357C, inside spu_func_00000A08).
 *
 * WHEN A VOICE IS AT REST, from the program's own code. With T the array object, V the voice's
 * object in local store and H the header buffer:
 *     flags = [H+4] = 0, [V+44] = 0, [V+64] = 0, [V+80] = [H+0]
 *   0x35A8  tests flags & 97          -> skips the full load
 *   0x35EC  tests [V+64]              -> skips the second load
 *   0x2800  flags = 0                 -> 0x2974; [V+44] = 0 -> 0x2A10; [V+64] = 0 -> 0x2B0C
 *           [V+64] = 0                -> 0x2B74; [V+44] = 0 -> 0x2BF0 whatever the state is
 *   0x1BC0  [V+44] = 0                -> returns
 *   0x2BF8  [V+80] = [H+0]            -> the value it has already
 *   0x361C  tests [V+64]              -> skips the second store
 *   0x3648  [H+4] = 0                 -> the value it has already
 *   0xD3D8  stores H: the bytes that 0xD318 fetched.
 * What is left of such a pass: H, the registers' save area under the stack pointer, and the
 * MFC's argument registers. The next voice that is not skipped overwrites all three before
 * anything reads them. The last voice of the array is never skipped, so the loop always ends
 * in the state the program would leave.
 *
 * WHY READING 8 BYTES HERE STANDS FOR THE FETCH. The decision depends on two words of the
 * header, state and flags, and they are read with one aligned 64-bit load: both from the same
 * instant. The other 104 bytes are only carried back to where they came from. So skipping is
 * the program's own pass with its fetch and its store both at that instant, which is one of the
 * orders the hardware allows. If the PPU writes the header later, it is seen in the next pass,
 * as when it writes just after the original store. One difference, in the PPU's favour: a write
 * that falls between fetch and store is lost in the original, and is kept here.
 *
 * THE STORE THAT IS NOT DONE. A line somebody holds a reservation on, or that the RSX can see,
 * is not skipped: the store has listeners there (spu_coh_notify_write, gcm_note_spu_put).
 *
 * SPU_REST=0 off, 1 on (default), 2 check: the original always runs, and what it did to every
 * voice foretold to be at rest is compared (nx_rest_verify). */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spu_context.h"
extern uint8_t* vm_base;
extern int spu_coh_is_reserved(uint32_t line);
extern int32_t cellGcmAddressToOffset(uint32_t address, uint32_t* offset);      /* 0: the RSX has this address mapped */
static inline int nx_rest_rsx(uint32_t ea) { uint32_t o; return cellGcmAddressToOffset(ea, &o) == 0; }
enum { NX_REST_HEADER = 112, NX_REST_GET = 0xD318, NX_REST_PUT = 0xD3D8 };
static struct { uint64_t loops, voices, rest, reserved, visible, wrong, raced, whole, wrong_whole; } nx_rest_count;

static inline __attribute__((always_inline)) uint32_t nx_rest_word(const uint8_t* ls, uint32_t a)
{
    uint32_t w; memcpy(&w, ls + (a & (SPU_LS_MASK & ~3u)), 4); return __builtin_bswap32(w);
}

/* 1 when voice INDEX is at rest. */
static inline __attribute__((always_inline)) int nx_rest_one(const uint8_t* ls, uint32_t voices, uint32_t table, uint32_t header, uint32_t index, uint32_t* where)
{
    const uint32_t v = nx_rest_word(ls, voices + 4 * index), ea = nx_rest_word(ls, table + 16 * index);
    if (nx_rest_word(ls, v + 44) | nx_rest_word(ls, v + 64) | (nx_rest_word(ls, v + 20) ^ header) | (ea & 127u) | !ea) return 0;
    const uint64_t w = __atomic_load_n((const uint64_t*)(const void*)(vm_base + ea), __ATOMIC_ACQUIRE);
    uint32_t state, flags; memcpy(&state, &w, 4); memcpy(&flags, (const uint8_t*)&w + 4, 4);
    if (flags || __builtin_bswap32(state) != nx_rest_word(ls, v + 80)) return 0;
    if (__builtin_expect(spu_coh_is_reserved(ea) != 0, 0)) { nx_rest_count.reserved++; return 0; }
    if (__builtin_expect(nx_rest_rsx(ea), 0)) { nx_rest_count.visible++; return 0; }
    *where = ea;
    return 1;
}

/* SPU_REST=2: the voice foretold last time round has been through the original by now. */
static struct { uint32_t on, ea, header, v, whole; uint8_t mem[NX_REST_HEADER], voice[128], ls[SPU_LS_SIZE]; } nx_rest_told;
static __attribute__((noinline, cold)) void nx_rest_verify(const uint8_t* ls, uint32_t sp)
{
    nx_rest_told.on = 0;
    const uint8_t* const h = ls + nx_rest_told.header;
    if (memcmp(h, nx_rest_told.mem, 8)) { nx_rest_count.raced++; return; }      /* the PPU wrote after our load: the fetch saw another header */
    if (memcmp(h + 8, nx_rest_told.mem + 8, NX_REST_HEADER - 8) || memcmp(ls + nx_rest_told.v, nx_rest_told.voice, sizeof nx_rest_told.voice)) {
        if (nx_rest_count.wrong++ < 8) fprintf(stderr, "[rest] WRONG voice %05X ea %08X\n", nx_rest_told.v, nx_rest_told.ea);
    }
    if (!nx_rest_told.whole) return;
    nx_rest_count.whole++;
    for (uint32_t a = 0; a < SPU_LS_SIZE; a += 16) {
        if (!memcmp(ls + a, nx_rest_told.ls + a, 16)) continue;
        if (a - nx_rest_told.header < NX_REST_HEADER || (a < sp + 32 && a + 512 >= sp)) continue;      /* the buffer; under the stack pointer, and the link slot above it */
        if (nx_rest_count.wrong_whole++ < 8) fprintf(stderr, "[rest] WRONG local store %05X, stack %05X\n", a, sp);
    }
}

/* How many voices from INDEX on the loop may pass over. */
static __attribute__((noinline)) uint32_t nx_rest(const uint8_t* ls, uint32_t sp, uint32_t t, uint32_t index)
{
    static int mode = -1;
    if (__builtin_expect(mode < 0, 0)) { const char* e = getenv("SPU_REST"); mode = e ? atoi(e) : 1; if (mode) fprintf(stderr, "[rest] voices at rest: %s\n", mode == 2 ? "checked" : "passed over"); }
    if (!mode) return 0;
    if (nx_rest_told.on) nx_rest_verify(ls, sp);
    const uint32_t kind = nx_rest_word(ls, t), count = nx_rest_word(ls, t + 4), voices = nx_rest_word(ls, t + 24), table = nx_rest_word(ls, t + 36);
    const uint32_t get = nx_rest_word(ls, kind + 16), put = nx_rest_word(ls, kind + 20), header = nx_rest_word(ls, nx_rest_word(ls, t + 32) + 20);
    uint32_t n = 0, ea = 0;
    if (get != NX_REST_GET || put != NX_REST_PUT || header & 15u || header + NX_REST_HEADER > SPU_LS_SIZE) {
        static uint32_t said;       /* never silent: an array this was not written for goes through the original */
        if (said < 4) { said++; fprintf(stderr, "[rest] array %05X left to the original: kind %05X get %05X put %05X header %05X count %u\n", t, kind, get, put, header, count); }
        return 0;
    }
    if (mode == 2) {
        nx_rest_count.voices++; nx_rest_count.loops += !index;
        if (index + 1 < count && nx_rest_one(ls, voices, table, header, index, &ea)) {
            nx_rest_told.v = nx_rest_word(ls, voices + 4 * index); nx_rest_told.ea = ea; nx_rest_told.header = header;
            memcpy(nx_rest_told.mem, vm_base + ea, NX_REST_HEADER); memcpy(nx_rest_told.voice, ls + nx_rest_told.v, sizeof nx_rest_told.voice);
            nx_rest_told.whole = nx_rest_count.rest++ % 61 == 0;
            if (nx_rest_told.whole) memcpy(nx_rest_told.ls, ls, SPU_LS_SIZE);
            nx_rest_told.on = 1;
        }
        if (nx_rest_count.voices % 1000000 == 0)
            fprintf(stderr, "[rest] walks %llu voices %llu at rest %llu wrong %llu; whole local store compared %llu wrong %llu; raced %llu, reserved %llu, seen by the RSX %llu\n",
                    (unsigned long long)nx_rest_count.loops, (unsigned long long)nx_rest_count.voices, (unsigned long long)nx_rest_count.rest, (unsigned long long)nx_rest_count.wrong,
                    (unsigned long long)nx_rest_count.whole, (unsigned long long)nx_rest_count.wrong_whole, (unsigned long long)nx_rest_count.raced, (unsigned long long)nx_rest_count.reserved, (unsigned long long)nx_rest_count.visible);
        return 0;
    }
    while (index + n + 1 < count && nx_rest_one(ls, voices, table, header, index + n, &ea)) n++;
    return n;
}
