/* NX_TEST_DOCK_CLOCKS=1, for measuring only: the clocks the system itself uses in the dock
 * (configuration 0x00010001: GPU 768 MHz, memory 1600 MHz, processor unchanged at 1020),
 * without a dock. Allowed by the console's owner for tests on the official charger, so it
 * does nothing without a charger. What was there before comes back when the game ends. */
#include "nx_platform.h"
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>

static const struct { PcvModuleId module; u32 hz; const char* name; } WANT[] = { { PcvModuleId_GPU, 768000000, "gpu" }, { PcvModuleId_EMC, 1600000000, "ram" } };
static u32 s_before[2];
static u32 rate(PcvModuleId module, u32 set)
{
    ClkrstSession s;
    u32 hz = 0;
    if (R_FAILED(clkrstOpenSession(&s, module, 3))) return 0;
    if (set) { const Result rc = clkrstSetClockRate(&s, set); if (R_FAILED(rc)) fprintf(stderr, "[switch-clock] refused: 0x%X\n", rc); }
    clkrstGetClockRate(&s, &hz);
    clkrstCloseSession(&s);
    return hz;
}
void nx_dock_clocks_start(void)
{
    const char* e = getenv("NX_TEST_DOCK_CLOCKS");
    PsmChargerType charger = PsmChargerType_Unconnected;
    if (!e || *e != '1') return;
    if (R_SUCCEEDED(psmInitialize())) { psmGetChargerType(&charger); psmExit(); }
    if (charger != PsmChargerType_EnoughPower) { fprintf(stderr, "[switch-clock] no full charger (%d): clocks left alone\n", (int)charger); return; }
    if (R_FAILED(clkrstInitialize())) return;
    for (int i = 0; i < 2; ++i) {
        s_before[i] = rate(WANT[i].module, 0);
        const u32 now = s_before[i] ? rate(WANT[i].module, WANT[i].hz) : 0;
        fprintf(stderr, "[switch-clock] %s %u -> %u\n", WANT[i].name, s_before[i], now);
    }
}
void nx_dock_clocks_end(void)
{
    for (int i = 0; i < 2; ++i) if (s_before[i]) { const u32 now = rate(WANT[i].module, s_before[i]); fprintf(stderr, "[switch-clock] %s back to %u\n", WANT[i].name, now); s_before[i] = 0; }
}
