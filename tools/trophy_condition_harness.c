/* SIMULATION: runs the game's own trophy dispatcher and its 12 check functions
 * (lifted PPU code, not rewritten here) against synthetic game state, and hands
 * what they request to the real sceNpTrophy HLE with the real TROPHY.TRP.
 *
 * Real:      event table, dispatcher 0x12b178, all check functions, HLE, pack
 *            parser, persistence, notification queue.
 * Simulated: the gameplay that fills the state, and the aoTrophy worker thread
 *            (0x1f8150/0x1f8434), replaced by sim_request below.
 * Built and run by tools/test_trophies.py. */
#include "libs/network/sceNpTrophy.c"
#include "libs/network/trophy_overlay.c"
#include "runtime/ppu/ppu_context.h"
#include <dirent.h>
#include <sys/mman.h>

uint8_t* vm_base;
uint32_t ppu_vm_size = 0x04000000u;
int g_resv_store_active;
uint32_t g_ww_lo, g_ww_hi;
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
void ps3_ww_report_inline(uint32_t a, uint64_t v, int w) { (void)a; (void)v; (void)w; }
int spu_coh_is_reserved(uint32_t a) { (void)a; return 0; }
void spu_coh_notify_write(uint32_t a) { (void)a; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
void (*g_ps3_guest_caller)(u32, u64, u64, u64, u64, u64, u64, u64, u64);
s32 cellSysutilQueueGuestCallbackArgs(u32 opd, const u64 args[8]) { (void)opd; (void)args; return 0; }
static void guest_cb(u32 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g_, u64 h, u64 i)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g_; (void)h; (void)i; }

void sim_dispatch(ppu_context*);      /* game function 0x12b178 */
void sim_enemy_defeated(ppu_context*); /* game function 0x12b270 */

#define TOC   0x32D5B0u
#define STACK 0x02000000u
#define SCR   0x02100000u /* scratch guest memory for HLE arguments */
#define MAP   0x02200000u /* synthetic ring map */
#define ENEMY 0x02300000u
#define SAVE  0x02400000u
enum { EV_RESULT, EV_GOAL, EV_BOSS, EV_ENEMY, EV_ENDING, EV_RANKING, EV_LIFE };

static uint32_t STAGE, SYS;   /* resolved from the TOC of the real ELF */
static uint8_t* image;        /* pristine copy of the loaded ELF */
static size_t   image_size = 0x01000000u;
static int      requested[64], nreq;
static int      failures, checks;

static uint32_t rd32(uint32_t a) { uint32_t v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); }
static void wr32(uint32_t a, uint32_t v) { v = __builtin_bswap32(v); memcpy(vm_base + a, &v, 4); }
static void wr16(uint32_t a, uint16_t v) { v = __builtin_bswap16(v); memcpy(vm_base + a, &v, 2); }

/* Same decision as worker 0x1f8434: ask for the state, unlock only if locked. */
void sim_request(ppu_context* ctx)
{
    int id = (int)ctx->gpr[3];
    if (nreq < 64) requested[nreq++] = id;
    if (sceNpTrophyGetTrophyInfo(1, 1, id, NULL, (void*)(uintptr_t)SCR) != CELL_OK) return;
    if (!vm_base[SCR + 12])
        sceNpTrophyUnlockTrophy(1, 1, id, (void*)(uintptr_t)(SCR + 64));
}

static void run(void (*f)(ppu_context*), uint32_t arg)
{
    ppu_context c;
    memset(&c, 0, sizeof c);
    c.gpr[1] = STACK; c.gpr[2] = TOC; c.gpr[3] = arg;
    f(&c);
}
static void event(int ev) { run(sim_dispatch, (uint32_t)ev); }

static void hle_start(void)
{
    if (s_trophy_initialized) sceNpTrophyTerm();
    memcpy(vm_base + SCR + 0x100, "NPWR00954", 10);
    if (sceNpTrophyInit(NULL, 0, 0, 0) || sceNpTrophyCreateContext((void*)(uintptr_t)(SCR + 0x200), (void*)(uintptr_t)(SCR + 0x100), NULL, 0) ||
        sceNpTrophyCreateHandle((void*)(uintptr_t)(SCR + 0x204)) || sceNpTrophyRegisterContext(1, 1, 0x300, 0, 0)) {
        puts("FAIL HLE start"); exit(1);
    }
}

/* Empties the notification queue between scenarios. */
static void queue_reset(void)
{
    for (int i = 0; i < QUEUE_MAX; i++) { free(g.q[i].icon_copy); g.q[i].icon_copy = NULL; }
    free(g.icon_live); g.icon_live = NULL;
    g.count = g.head = g.showing = 0;
}
/* Reboots the "game": pristine ELF memory, cleared request array and queue. */
static void reboot(void)
{
    memcpy(vm_base, image, image_size);
    memset(vm_base + MAP, 0, 0x400000);
    STAGE = rd32(TOC - 0x31A0);
    SYS   = rd32(TOC - 0x31A4);
    wr32(TOC - 0x4520, SAVE);             /* save-data base */
    wr32(rd32(TOC - 0x45BC), 0);          /* global gate open */
    wr16(SYS + 24, 1);                    /* neutral: Splash Hill Act 2 */
    wr32(SYS + 40, 60 * 60 * 5);
    wr32(STAGE + 40, 4);
    nreq = 0; queue_reset();
    hle_start();
}
static void wipe(void)
{
    char p[1100]; struct dirent* e;
    if (s_trophy_initialized) sceNpTrophyTerm();
    DIR* d = opendir(s_storage_path);
    while (d && (e = readdir(d))) if (e->d_name[0] != '.') { snprintf(p, sizeof p, "%s/%s", s_storage_path, e->d_name); unlink(p); }
    if (d) closedir(d);
}
static void fresh(void) { wipe(); reboot(); }

static uint32_t unlocked_mask(void)
{
    uint32_t m = 0;
    for (int i = 0; i < 12; i++) if (s_contexts[1].unlocked[i]) m |= 1u << i;
    return m;
}
#define T(n) (1u << (n))
static void expect(int id, const char* kind, const char* what, uint32_t want)
{
    uint32_t got = unlocked_mask();
    int queued = g.count, n = __builtin_popcount(want), ok = got == want && queued == n;
    checks++; failures += !ok;
    printf("RESULT\t%s\t#%d\t%s\t%s\tunlocked=%03x want=%03x cards=%d\n", ok ? "PASS" : "FAIL", id, kind, what, got, want, queued);
}
#define POS(id, what) expect(id, "positive", what, T(id))
#define NEG(id, what) expect(id, "negative", what, 0)

static uint32_t rec(int stage) { return SAVE + 8 + (uint32_t)(stage > 16 ? 16 : stage) * 28 + 0x18; }
static void rings(uint16_t a, uint16_t b)  /* 2x1 blocks holding a and b rings */
{
    wr32(rd32(TOC - 0x567C) + 0x2C, MAP);
    wr16(MAP, 2); wr16(MAP + 2, 1);
    wr32(MAP + 4, 0x100); wr32(MAP + 8, 0x110);
    wr16(MAP + 0x100, a); wr16(MAP + 0x110, b);
}
static int is_boss(int s)    { return rd32(rd32(TOC - 0x319C) + (uint32_t)s * 4) == 1; }
static int is_regular(int s) { return s < 28 && rd32(rd32(TOC - 0x319C) + (uint32_t)s * 4) == 0; }
static void golden_setup(int current)
{
    fresh();
    for (int s = 0; s < 28; s++) if (is_regular(s) && s != current) wr32(rec(s), 1u << 26);
    wr16(SYS + 24, (uint16_t)current);
    wr32(STAGE, 0x02000000);
}
static void ranking_setup(void)
{
    fresh();
    for (int s = 0; s <= 16; s++) wr32(rec(s), 3u << 27);
    for (int s = 21; s < 28; s++) wr32(SAVE + 0x1E4 + (uint32_t)(s - 21) * 12 + 8, 0x03000000);
}
static void defeat_enemy(uint16_t type, uint16_t sub)
{
    wr16(ENEMY + 0x18, type); wr32(ENEMY + 0x2BC, ENEMY + 0x400); wr16(ENEMY + 0x402, sub);
    run(sim_enemy_defeated, ENEMY);
}

int main(int argc, char** argv)
{
    char dir[] = "/tmp/trophy-sim-XXXXXX";
    uint8_t eh[64];
    if (argc < 2 || !mkdtemp(dir)) return 2;
    vm_base = mmap(NULL, ppu_vm_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    image = calloc(1, image_size);
    FILE* f = fopen(argv[1], "rb");
    if (!f || fread(eh, 1, 64, f) != 64 || memcmp(eh, "\177ELF", 4)) return 2;
#define BE64(p) __builtin_bswap64(*(const uint64_t*)(const void*)(p))
    for (int i = 0; i < eh[57]; i++) {
        uint64_t ph[7];
        fseek(f, (long)(BE64(eh + 32) + (uint64_t)i * 56), SEEK_SET);
        if (fread(ph, 8, 7, f) != 7) return 2;
        uint64_t off = __builtin_bswap64(ph[1]), va = __builtin_bswap64(ph[2]), sz = __builtin_bswap64(ph[4]);
        if ((__builtin_bswap64(ph[0]) >> 32) != 1 || !sz || va + sz > image_size) continue;
        fseek(f, (long)off, SEEK_SET);
        if (fread(image + va, 1, sz, f) != sz) return 2;
    }
    fclose(f);
    snprintf(s_storage_path, sizeof s_storage_path, "%s", dir); s_storage_path_set = 1;
    g_ps3_guest_caller = guest_cb;

    /* 0: Splash Hill Act 1 result screen. Its default time is slow, so #10 stays locked. */
    fresh(); wr16(SYS + 24, 0); event(EV_RESULT); POS(0, "result of stage 0");
    fresh(); event(EV_RESULT); NEG(0, "result of stage 1");
    fresh(); wr16(SYS + 24, 0); event(EV_GOAL); NEG(0, "stage 0 but goal event only");
    /* 1: bosses */
    for (int s = 0; s < 28; s++) {
        char w[48]; fresh(); wr16(SYS + 24, (uint16_t)s); event(EV_BOSS);
        snprintf(w, sizeof w, "boss event on stage %d", s);
        if (is_boss(s)) POS(1, w); else NEG(1, w);
    }
    /* 2: emerald flag */
    fresh(); wr16(SYS + 24, 22); wr32(STAGE, 0x10000); event(EV_RESULT); POS(2, "emerald touched");
    fresh(); wr16(SYS + 24, 22); event(EV_RESULT); NEG(2, "special stage lost");
    fresh(); wr16(SYS + 24, 22); wr32(STAGE, 0x20000); event(EV_RESULT); NEG(2, "only flag 0x20000");
    /* 3: enemy counter through the game's own counting function */
    fresh(); for (int i = 0; i < 999; i++) defeat_enemy(2, 0);
    event(EV_ENEMY); NEG(3, "999 enemies");
    defeat_enemy(2, 0); POS(3, "1000th enemy");
    defeat_enemy(2, 0); POS(3, "1001st enemy: no second card");
    fresh(); for (int i = 0; i < 1200; i++) defeat_enemy(3, 0);
    NEG(3, "1200 objects of another type");
    fresh(); for (int i = 0; i < 1200; i++) defeat_enemy(2, 39);
    NEG(3, "1200 objects with sub-id 39");
    /* 4: Super Sonic in every regular act */
    golden_setup(14); event(EV_GOAL); POS(4, "12th act finished as Super Sonic");
    golden_setup(14); wr32(STAGE, 0); event(EV_GOAL); NEG(4, "last act finished as normal Sonic");
    for (int s = 0; s < 28; s++) if (is_regular(s) && s != 14) {
        char w[48]; golden_setup(14); wr32(rec(s), 0); event(EV_GOAL);
        snprintf(w, sizeof w, "act id %d missing", s); NEG(4, w);
    }
    golden_setup(3); event(EV_GOAL); NEG(4, "goal event on a boss stage");
    /* 5: ending */
    fresh(); event(EV_ENDING); POS(5, "ending event");
    fresh(); wr16(SYS + 24, 20); event(EV_RESULT); NEG(5, "result of the last stage without ending");
    /* 6: ranking */
    ranking_setup(); event(EV_RANKING); POS(6, "score and time everywhere");
    for (int s = 0; s < 28; s++) if (s <= 16 || s >= 21) for (int k = 0; k < 2; k++) {
        char w[64]; ranking_setup();
        if (s <= 16) wr32(rec(s), k ? 1u << 27 : 1u << 28);
        else wr32(SAVE + 0x1E4 + (uint32_t)(s - 21) * 12 + 8, k ? 0x01000000u : 0x02000000u);
        event(EV_RANKING);
        snprintf(w, sizeof w, "stage %d without %s", s, k ? "time" : "score"); NEG(6, w);
    }
    /* 7: every ring of Special Stage 1 (stage cleared, emerald already owned) */
    fresh(); wr16(SYS + 24, 21); wr32(STAGE, 0x20000); rings(100, 50); wr32(SYS + 32, 150); event(EV_RESULT); POS(7, "150 of 150 rings");
    fresh(); wr16(SYS + 24, 21); wr32(STAGE, 0x20000); rings(100, 50); wr32(SYS + 32, 149); event(EV_RESULT); NEG(7, "149 of 150 rings");
    fresh(); wr16(SYS + 24, 21); rings(100, 50); wr32(SYS + 32, 150); event(EV_RESULT); NEG(7, "all rings but stage failed");
    fresh(); wr16(SYS + 24, 22); wr32(STAGE, 0x20000); rings(100, 50); wr32(SYS + 32, 150); event(EV_RESULT); NEG(7, "all rings in Special Stage 2");
    /* 8: lives; the HUD shows the internal value minus one */
    fresh(); wr32(STAGE + 40, 100); event(EV_LIFE); POS(8, "internal 100, HUD 99");
    fresh(); wr32(STAGE + 40, 99); event(EV_LIFE); NEG(8, "internal 99, HUD 98");
    /* 9: seventh emerald. #2 shares the event and flag, so it comes along. */
    fresh(); wr16(SYS + 24, 27); wr32(STAGE, 0x10000); wr32(SYS + 4, 0x20); event(EV_RESULT);
    expect(9, "positive", "seventh emerald (with #2)", T(9) | T(2));
    fresh(); wr16(SYS + 24, 26); wr32(STAGE, 0x10000); event(EV_RESULT);
    expect(9, "negative", "emerald, set incomplete (only #2)", T(2));
    fresh(); wr16(SYS + 24, 26); wr32(SYS + 4, 0x20); event(EV_RESULT); NEG(9, "set complete, no emerald now");
    /* 10: Splash Hill Act 1 within a minute. #0 shares the event. */
#define SPEED(kind, what, frames, mode, flags, want) do { fresh(); wr16(SYS + 24, 0); wr32(SYS + 40, frames); wr32(SYS + 20, mode); wr32(SYS + 4, flags); event(EV_RESULT); expect(10, kind, what, want); } while (0)
    SPEED("positive", "0:59.xx (with #0)", 3599, 0, 0, T(10) | T(0));
    SPEED("positive", "exactly 1:00.00 (with #0)", 3600, 0, 0, T(10) | T(0));
    SPEED("negative", "1:00.01 (only #0)", 3601, 0, 0, T(0));
    SPEED("negative", "fast, resumed from checkpoint (only #0)", 3000, 0, 0x100, T(0));
    SPEED("positive", "time attack with the resume flag (with #0)", 3000, 1, 0x100, T(10) | T(0));
    fresh(); wr32(SYS + 40, 1200); event(EV_RESULT); NEG(10, "20 s in another act");
    /* 11: E.G.G. Station without damage */
    fresh(); wr16(SYS + 24, 16); event(EV_RESULT); POS(11, "stage 16 undamaged");
    fresh(); wr16(SYS + 24, 16); wr32(STAGE + 168, 1); event(EV_RESULT); NEG(11, "stage 16 damaged");
    fresh(); wr16(SYS + 24, 16); wr32(STAGE, 0x04000000); event(EV_RESULT); NEG(11, "resumed from checkpoint");
    fresh(); wr16(SYS + 24, 15); event(EV_RESULT); NEG(11, "undamaged elsewhere");

    /* Global gate closed: nothing may be requested. */
    fresh(); wr32(rd32(TOC - 0x45BC), 1); wr16(SYS + 24, 0); event(EV_RESULT); event(EV_ENDING); NEG(-1, "global gate closed");

    /* Whole life cycle: all 12 in one save, across reboots, nothing repeated. */
    {
        uint32_t want = 0; int bad = 0;
#define STEP(id, setup, ev) do { reboot(); setup; event(ev); want |= T(id); if (unlocked_mask() != want || g.count != 1 || g.q[0].notice.trophy_id != (id)) { bad++; printf("life cycle broke at #%d: %03x\n", id, unlocked_mask()); } \
        const TrophyPackEntry* e = trophy_pack_find(&s_pack, id); if (!e || strcmp(g.q[0].notice.name, e->name) || strcmp(g.q[0].notice.detail, e->detail)) bad++; \
        event(ev); if (g.count != 1) bad++; } while (0)
        wipe();
        STEP(0, wr16(SYS + 24, 0), EV_RESULT);
        STEP(1, wr16(SYS + 24, 3), EV_BOSS);
        STEP(2, wr32(STAGE, 0x10000), EV_RESULT);
        STEP(3, wr32(SYS + 56, 1000), EV_ENEMY);
        STEP(4, { for (int s = 0; s < 28; s++) if (is_regular(s)) wr32(rec(s), 1u << 26); wr16(SYS + 24, 0); wr32(STAGE, 0x02000000); }, EV_GOAL);
        STEP(5, (void)0, EV_ENDING);
        STEP(6, { for (int s = 0; s <= 16; s++) wr32(rec(s), 3u << 27); for (int s = 21; s < 28; s++) wr32(SAVE + 0x1E4 + (uint32_t)(s - 21) * 12 + 8, 0x03000000); }, EV_RANKING);
        STEP(7, { wr16(SYS + 24, 21); wr32(STAGE, 0x20000); rings(1, 1); wr32(SYS + 32, 2); }, EV_RESULT);
        STEP(8, wr32(STAGE + 40, 100), EV_LIFE);
        STEP(9, { wr32(STAGE, 0x10000); wr32(SYS + 4, 0x20); }, EV_RESULT);
        STEP(10, { wr16(SYS + 24, 0); wr32(SYS + 40, 3000); }, EV_RESULT);
        STEP(11, wr16(SYS + 24, 16), EV_RESULT);
        reboot();
        wr16(SYS + 24, 0); event(EV_RESULT); event(EV_ENDING);
        if (unlocked_mask() != 0xFFF || g.count != 0) bad++;
        checks++; failures += bad != 0;
        printf("RESULT\t%s\t#-1\tlifecycle\tall 12 unlocked over 12 reboots, one card each, then silent\tmask=%03x\n", bad ? "FAIL" : "PASS", unlocked_mask());
    }
    wipe(); rmdir(dir); queue_reset(); free(image);
    printf("SUMMARY %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
