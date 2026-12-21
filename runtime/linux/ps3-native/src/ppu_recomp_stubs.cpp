/*
 * ppu_recomp_stubs.cpp -- Weak stubs for ppu_recomp.h declarations.
 *
 * The real implementations come from the lifted game code (ppu_recomp.c).
 * These stubs allow the build to succeed before lifting.
 */

#include "ppu_recomp.h"

/* Stubs for ppu_recomp_register and ppu_guest_call are defined inline in
 * ppu_recomp.h (as no-ops) when the real lifted code is not linked.
 * The VM accessor stubs below exist in case any path calls them before
 * ps3recomp_runtime sets up the real implementations. */
__attribute__((weak))
uint8_t vm_read8(uint64_t addr) { (void)addr; return 0; }
__attribute__((weak))
uint16_t vm_read16(uint64_t addr) { (void)addr; return 0; }
__attribute__((weak))
uint32_t vm_read32(uint64_t addr) { (void)addr; return 0; }
__attribute__((weak))
uint64_t vm_read64(uint64_t addr) { (void)addr; return 0; }
__attribute__((weak))
void vm_write8(uint64_t addr, uint8_t val) { (void)addr; (void)val; }
__attribute__((weak))
void vm_write16(uint64_t addr, uint16_t val) { (void)addr; (void)val; }
__attribute__((weak))
void vm_write32(uint64_t addr, uint32_t val) { (void)addr; (void)val; }
__attribute__((weak))
void vm_write64(uint64_t addr, uint64_t val) { (void)addr; (void)val; }

/* Weak stub for ppu_recomp_register: no-op when no lifted code is linked. */
__attribute__((weak))
void ppu_recomp_register(void) {
    /* No lifted functions registered. */
}

/* Weak stubs for the game-specific function table.
 * Note: cannot use 'const' with weak symbols in C++; the real lifted
 * ppu_recomp.c provides the const-correct definitions at link time. */
__attribute__((weak))
func_entry function_table[] = { {0, NULL, NULL} };
__attribute__((weak))
uint64_t function_table_count = 0;

/* Weak stub for guest callback dispatch */
__attribute__((weak))
uint64_t ppu_guest_call(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t a2,
                        uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6,
                        uint64_t a7) {
    (void)opd; (void)a0; (void)a1; (void)a2; (void)a3;
    (void)a4; (void)a5; (void)a6; (void)a7;
    return 0;
}
