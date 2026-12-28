/* Unlock, duplicate suppression, notification text, persistence, reload and
 * recovery of a damaged save, using the HLE. Run via tools/test_trophies.py. */
#include "../sceNpTrophy.c"
#include "../trophy_overlay.c"
#include <assert.h>

uint8_t* vm_base;
uint32_t ppu_vm_size;
int g_resv_store_active;
uint32_t g_ww_lo, g_ww_hi;
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
void ps3_ww_report_inline(uint32_t a, uint64_t v, int w) { (void)a; (void)v; (void)w; }
int spu_coh_is_reserved(uint32_t a) { (void)a; return 0; }
void spu_coh_notify_write(uint32_t a) { (void)a; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
void (*g_ps3_guest_caller)(u32, u64, u64, u64, u64, u64, u64, u64, u64);
s32 cellSysutilQueueGuestCallbackArgs(u32 opd, const u64 args[8])
{
    (void)opd; (void)args; return 0;
}
static void callback(u32 opd, u64 context, u64 status, u64 completed, u64 total,
                     u64 arg, u64 a, u64 b, u64 c)
{
    (void)opd; (void)context; (void)status; (void)completed; (void)total;
    (void)arg; (void)a; (void)b; (void)c;
}

static char root[] = "/tmp/ps3recomp-trophy-unlock-XXXXXX";

static const char* file(const char* suffix)
{
    static char p[512];
    snprintf(p, sizeof p, "%s/NPWR00954%s", root, suffix);
    return p;
}
static void put(const char* suffix, const char* text)
{
    FILE* f = fopen(file(suffix), "wb");
    assert(f); fputs(text, f); fclose(f);
}
static void clear(void)
{
    unlink(file(".json")); unlink(file(".json.bak")); unlink(file(".achievements.json"));
}
/* Empties the notification queue between scenarios. */
static void queue_reset(void)
{
    for (int i = 0; i < QUEUE_MAX; i++) { free(g.q[i].icon_copy); g.q[i].icon_copy = NULL; }
    free(g.icon_live); g.icon_live = NULL;
    g.count = g.head = g.showing = 0;
}
static void start(void)
{
    queue_reset();
    assert(sceNpTrophyInit(NULL, 0, 0, 0) == CELL_OK);
    assert(sceNpTrophyCreateContext((void*)0x200, (void*)0x100, NULL, 0) == CELL_OK);
    assert(sceNpTrophyCreateHandle((void*)0x204) == CELL_OK);
    assert(sceNpTrophyRegisterContext(1, 1, 0x300, 0, 0) == CELL_OK);
}
static int unlock(int id) { return sceNpTrophyUnlockTrophy(1, 1, id, (void*)0x210); }

/* The card the player sees, as the compositor receives it. */
static void card(const char* lang, int id)
{
    static unsigned char px[TROPHY_OVERLAY_W * TROPHY_OVERLAY_H * 4];
    const char* dir = getenv("TROPHY_CARD_DIR");
    char p[1024]; int slide; float alpha;
    assert(trophy_overlay_raster(px, TROPHY_OVERLAY_W, TROPHY_OVERLAY_H, &slide, &alpha));
    if (!dir) return;
    snprintf(p, sizeof p, "%s/%s-%02d.ppm", dir, lang, id);
    FILE* f = fopen(p, "wb"); assert(f);
    fprintf(f, "P6 %d %d 255\n", TROPHY_OVERLAY_W, TROPHY_OVERLAY_H);
    for (int i = 0; i < TROPHY_OVERLAY_W * TROPHY_OVERLAY_H; i++) fwrite(px + i * 4, 1, 3, f);
    fclose(f);
}

int main(void)
{
    assert(mkdtemp(root));
    vm_base = calloc(1, 65536); assert(vm_base);
    strcpy((char*)vm_base + 0x400, root);
    sceNpTrophySetStoragePath((void*)0x400);
    memcpy(vm_base + 0x100, "NPWR00954", 10);
    g_ps3_guest_caller = callback;
    setenv("SONIC4_TROPHY_ANIM", "0", 1);

    /* Unlock, duplicate, platinum sentinel, bad ids. */
    start();
    assert(unlock(0) == CELL_OK && g.count == 1);
    assert(unlock(0) == SCE_NP_TROPHY_ERROR_ALREADY_UNLOCKED && g.count == 1);
    assert(unlock(2) == CELL_OK && g.count == 2);
    assert((SceNpTrophyId)vm_read32(0x210) == SCE_NP_TROPHY_INVALID_TROPHY_ID);
    assert(unlock(-1) == SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT);
    assert(unlock(SCE_NP_TROPHY_MAX_NUM_TROPHIES) == SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT);
    assert(g.count == 2);
    u64 when = s_contexts[1].unlock_time[0];
    assert(when);
    /* No Term: the save must already be on disk if the game is killed. */
    s_trophy_initialized = 0; trophy_pack_free(&s_pack);

    start();
    assert(s_contexts[1].unlocked[0] && s_contexts[1].unlocked[2] && !s_contexts[1].unlocked[1]);
    assert(s_contexts[1].unlock_time[0] == when);
    assert(unlock(0) == SCE_NP_TROPHY_ERROR_ALREADY_UNLOCKED && g.count == 0);
    assert(sceNpTrophyTerm() == CELL_OK);

    /* Primary cut short: recover from the richer copy, and keep the backup. */
    put(".json", "{\n  \"trophies\": [\n    { \"id\": 0, \"times");
    start();
    assert(s_contexts[1].unlocked[0] && s_contexts[1].unlocked[2]);
    assert(unlock(5) == CELL_OK);
    assert(trophy_file_valid(file(".json")) && trophy_file_valid(file(".json.bak")));
    assert(sceNpTrophyTerm() == CELL_OK);

    /* Primary empty and no richer copy: the backup is used. */
    clear();
    put(".json", "");
    put(".json.bak", "{\n  \"trophies\": [\n    { \"id\": 7, \"timestamp\": 99 }\n  ]\n}\n");
    start();
    assert(s_contexts[1].unlocked[7] && s_contexts[1].unlock_time[7] == 99 && !s_contexts[1].unlocked[0]);
    assert(sceNpTrophyTerm() == CELL_OK);

    /* Everything damaged: starts locked without failing. */
    clear(); put(".json", "garbage"); put(".json.bak", "{");
    start();
    assert(trophy_count_unlocked(&s_contexts[1]) == 0);
    assert(sceNpTrophyTerm() == CELL_OK);
    clear();

    /* Latin letters are drawn; other scripts switch the whole card to English. */
    assert(!has_non_latin_glyphs("Zdobądź wszystkie pierścienie; ĆŁŃŚŹŻ"));
    assert(!has_non_latin_glyphs("Altın Parıltı, İşğ"));
    assert(has_non_latin_glyphs("物語") && has_non_latin_glyphs("Исто"));
    for (size_t i = 0; i < sizeof LATIN_EXT / sizeof LATIN_EXT[0]; i++) {
        unsigned char a[8], q[8];
        glyph_for_codepoint(LATIN_EXT[i].cp, a); glyph_for_codepoint('?', q);
        assert(memcmp(a, q, 8) != 0);
        assert(memcmp(a, FONT8[LATIN_EXT[i].base - 32], 8) != 0);
    }

    /* With the real pack: the card carries the name and detail of its own id. */
    if (trophy_pack_find_trp((char*)(vm_base + 0x800), 1024) && getenv("TROPHY_DATA_DIR")) {
        const char* langs[] = { "en", "ja", "fr", "es", "de", "it", "pt-BR", "pt-PT", "ko", "zh-CN", "zh-TW", "ru", "nl", "pl", "tr", "uk" };
        for (size_t l = 0; l < sizeof langs / sizeof langs[0]; l++) {
            char sup[1024];
            snprintf(sup, sizeof sup, "%s/trophy_%s.json", getenv("TROPHY_DATA_DIR"), langs[l]);
            setenv("SONIC4_TROPHY_LANG", langs[l], 1);
            setenv("SONIC4_TROPHY_SUPPLEMENTARY", sup, 1);
            for (int id = 0; id < 12; id++) {
                start();
                assert(s_pack.count == 12 && unlock(id) == CELL_OK && g.count == 1);
                const TrophyPackEntry* e = trophy_pack_find(&s_pack, id);
                const TrophyOverlayNotice* n = &g.q[g.head].notice;
                assert(e && n->trophy_id == id && n->grade == e->grade && n->icon_rgba);
                assert(!strcmp(n->name, e->name) && !strcmp(n->detail, e->detail));
                assert(!strcmp(n->name_en, e->name_en) && n->name_en[0] && n->detail_en[0]);
                card(langs[l], id);
                assert(sceNpTrophyTerm() == CELL_OK);
                clear();
            }
        }
        puts("192 notification cards carry the texts of their own trophy");
    } else {
        puts("NOTE: no TROPHY.TRP, notification texts not checked");
    }

    queue_reset();
    assert(rmdir(root) == 0);
    free(vm_base);
    puts("Unlock, duplicates, persistence, recovery and notification checks passed");
    return 0;
}
