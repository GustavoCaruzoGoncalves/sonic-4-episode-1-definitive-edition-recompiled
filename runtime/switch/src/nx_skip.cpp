#include "nx_skip.h"
#include <stdlib.h>
nx_skip_state_t nx_skip;
// Without the subchannel fix (cellGcmSys.c) the 2D commands change 3D registers behind this file's back, so it needs that fix.
static int read_switch(void)
{
    const char *e = getenv("NX_SKIP"), *fix = getenv("PS3RECOMP_SUBCHANNEL_OBJECTS");
    return fix && *fix == '0' ? 0 : e ? atoi(e) : 1;
}
int nx_skip_on = 0;
extern "C" void nx_skip_start(void) { nx_skip_on = read_switch(); }     // from nx_main.cpp: the options are not in the environment before main
uint64_t nx_skip_seen[6], nx_skip_done[6];
struct pixel_slot { uint32_t where, epoch, loc; uint8_t v[16]; };
static pixel_slot s_pixel[1u << 12];
// A vertex program is a ready block of commands; besides the program it can carry constants of its own.
struct program_slot { uint32_t at, size, epoch, n; uint32_t slot[24], src[24]; };
static program_slot s_program[256];
void nx_skip_forget_state(void) { nx_skip.rs.ok = false; }
void nx_skip_forget(void) { memset(nx_skip.known, 0, sizeof nx_skip.known); nx_skip.program = 0; nx_skip.rs.ok = false; nx_skip.epoch++; }
bool nx_skip_program(uint32_t object)
{
    if (!nx_skip_on) return false;
    nx_skip_begin(); nx_skip_seen[3]++;
    const uint32_t at = nx_skip_be(object + 4), size = nx_skip_be(object + 8);
    program_slot& k = s_program[at * 2654435761u >> 24];
    if (k.at != at || k.size != size || k.epoch != nx_skip.epoch) {
        k.at = at; k.size = size; k.epoch = nx_skip.epoch; k.n = 0;
        for (uint32_t q = at; q < at + size;) {
            const uint32_t h = nx_skip_be(q), n = h >> 18 & 0x7FF;
            if (h & 0xE0000003u) { k.epoch--; nx_skip_forget(); return false; }                     // not a plain command: leave it alone
            if ((h & 0x1FFC) == 0x1EFC) for (uint32_t i = 0; i + 1 < n; i += 4) {
                if (k.n == 24 || (n - 1) % 4) { k.epoch--; nx_skip_forget(); return false; }
                k.slot[k.n] = nx_skip_be(q + 4) + i / 4; k.src[k.n++] = q + 8 + 4 * i;
            }
            q += 4 + 4 * n;
        }
    }
    bool same = at == nx_skip.program && size == nx_skip.program_size;
    for (uint32_t i = 0; i < k.n; i++) {
        const uint32_t s = k.slot[i]; const uint8_t* p = vm_base + k.src[i];
        if (s >= 512) { nx_skip_forget(); return false; }
        if (nx_skip_known(s, 1) && !memcmp(nx_skip.c[s], p, 16)) continue;
        same = false; memcpy(nx_skip.c[s], p, 16); nx_skip_know(s, 1);
    }
    nx_skip.program = at; nx_skip.program_size = size;
    nx_skip_done[3] += same;
    return same;
}
// The value goes into the microcode, at every place where the program uses it.
bool nx_skip_pixel(uint32_t program, uint32_t entry_at, uint32_t value)
{
    if (!nx_skip_on) return false;
    nx_skip_begin(); nx_skip_seen[4]++;
    const uint32_t e = nx_skip_be(entry_at), loc = vm_base[program + 0x2C];
    if (e == 0xFFFFFFFFu) return false;
    const uint32_t i = vm_base[e] == 1 ? vm_base[e + 1] : (uint32_t)vm_base[e + 2] << 8 | vm_base[e + 3];
    if (!i) return false;
    const uint32_t t = e + 4 * i, n = nx_skip_be(t);
    const uint8_t* const p = vm_base + value;
    bool same = true;
    for (uint32_t k = 1; k <= n; k++) {
        const uint32_t o = nx_skip_be(t + 4 * k);
        pixel_slot& f = s_pixel[(o >> 4) * 2654435761u >> 20];
        if (f.epoch == nx_skip.epoch && f.where == o && f.loc == loc && !memcmp(f.v, p, 16)) continue;
        same = false; f.where = o; f.loc = loc; f.epoch = nx_skip.epoch; memcpy(f.v, p, 16);
    }
    nx_skip_done[4] += same;
    return same;
}
// fn_00155F68: reads 40 bytes of the material, one field of the object and one global, and leaves a pointer behind.
bool nx_skip_render_state(uint32_t object, uint32_t material)
{
    if (!nx_skip_on) return false;
    nx_skip_begin(); nx_skip_seen[5]++;
    uint32_t global; uint64_t field;
    memcpy(&global, vm_base + 0x45DB40u, 4); memcpy(&field, vm_base + object + 0x38, 8);
    if (nx_skip.rs.ok && nx_skip.rs.global == global && nx_skip.rs.object == field && !memcmp(nx_skip.rs.material, vm_base + material, 40)) {
        const uint32_t v = __builtin_bswap32(material); memcpy(vm_base + 0x45E0D4u, &v, 4);
        nx_skip_done[5]++; return true;
    }
    nx_skip.rs.global = global; nx_skip.rs.object = field; memcpy(nx_skip.rs.material, vm_base + material, 40); nx_skip.rs.ok = true;
    return false;
}
