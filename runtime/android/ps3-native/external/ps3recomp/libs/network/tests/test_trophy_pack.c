/* Standalone checks for the original TROPHY.TRP parser, unlock persistence
 * helpers and the in-game notification queue. */
#include "../trophy_pack.h"
#include "../trophy_overlay.h"
#include "../sceNpTrophy.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char* trp_path(void)
{
    const char* forced = getenv("SONIC4_TROPHY_TRP");
    if (forced && forced[0]) return forced;
    static char path[1024];
    const char* home = getenv("HOME");
    snprintf(path, sizeof path, "%s/.local/share/Sonic4Recomp/Games/NPEB00153/Prepared/runtime_disc_root/PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP", home ? home : ".");
    return path;
}

int main(void)
{
    TrophyPack pack;
    const char* path = trp_path();
    const char* langs[] = { "en", "ja", "fr", "es", "de", "it" };
    unsigned char pixels[TROPHY_OVERLAY_W * TROPHY_OVERLAY_H * 4];
    int slide = 0;
    float alpha = 1.f;
    TrophyOverlayNotice notice;

    memset(&pack, 0, sizeof pack);
    if (access(path, R_OK) != 0) {
        puts("SKIP: original TROPHY.TRP is not available");
        return 0;
    }

    for (size_t li = 0; li < sizeof(langs) / sizeof(langs[0]); ++li) {
        int seen[12];
        memset(seen, 0, sizeof seen);
        memset(&pack, 0, sizeof pack);
        assert(trophy_pack_load_trp(path, langs[li], &pack));
        assert(pack.loaded);
        assert(pack.count == 12);
        assert(pack.bronze == 8);
        assert(pack.silver == 3);
        assert(pack.gold == 1);
        assert(pack.platinum == 0);
        for (int i = 0; i < pack.count; ++i) {
            const TrophyPackEntry* t = &pack.trophies[i];
            assert(t->id >= 0 && t->id < 12);
            assert(!seen[t->id]);
            seen[t->id] = 1;
            assert(t->name[0] != '\0');
            assert(t->detail[0] != '\0');
            assert(strstr(t->name, "??") == NULL);
            assert(strstr(t->detail, "??") == NULL);
            assert(t->icon_rgba && t->icon_w == 240 && t->icon_h == 240);
        }
        if (strcmp(langs[li], "en") == 0) {
            assert(strcmp(pack.trophies[0].name, "The Story Begins") == 0);
            assert(strcmp(pack.trophies[0].detail, "Clear SPLASH HILL ZONE, ACT 1.") == 0);
            assert(pack.trophies[11].grade == SCE_NP_TROPHY_GRADE_GOLD);
        } else if (strcmp(langs[li], "ja") == 0) {
            assert(strcmp(pack.trophies[0].name, "物語の幕開け") == 0);
        } else if (strcmp(langs[li], "fr") == 0) {
            assert(strcmp(pack.trophies[11].name, "Intouchable") == 0);
        }
        trophy_pack_free(&pack);
    }

    /* Exercise UTF-8 overlay rasterization including accented Latin-1,
     * English fallback for Japanese CJK, and simultaneous queue entries. */
    setenv("SONIC4_TROPHY_NOTIFY", "1", 1);
    setenv("SONIC4_TROPHY_INGAME", "1", 1);
    setenv("SONIC4_TROPHY_ANIM", "0", 1);
    setenv("SONIC4_TROPHY_NOTIFY_MS", "1500", 1);
    trophy_overlay_configure_from_env();

    memset(&notice, 0, sizeof notice);
    notice.trophy_id = 0;
    notice.grade = SCE_NP_TROPHY_GRADE_BRONZE;
    snprintf(notice.name, sizeof notice.name, "Éclair doré");
    snprintf(notice.detail, sizeof notice.detail, "¡Has superado todas las fases! · Übung macht den Meister");
    snprintf(notice.name_en, sizeof notice.name_en, "The Story Begins");
    snprintf(notice.detail_en, sizeof notice.detail_en, "Clear SPLASH HILL ZONE, ACT 1.");
    trophy_overlay_enqueue(&notice);

    /* Non-Latin Japanese text falls back cleanly to name_en/detail_en. */
    memset(&notice, 0, sizeof notice);
    notice.trophy_id = 2;
    notice.grade = SCE_NP_TROPHY_GRADE_SILVER;
    snprintf(notice.name, sizeof notice.name, "物語の幕開け");
    snprintf(notice.detail, sizeof notice.detail, "テスト");
    snprintf(notice.name_en, sizeof notice.name_en, "The First Chaos Emerald");
    snprintf(notice.detail_en, sizeof notice.detail_en, "Collect your first Chaos Emerald.");
    trophy_overlay_enqueue(&notice);

    assert(trophy_overlay_active());
    assert(trophy_overlay_raster(pixels, TROPHY_OVERLAY_W, TROPHY_OVERLAY_H, &slide, &alpha));
    assert(pixels[3] == 255);

    setenv("SONIC4_TROPHY_NOTIFY", "0", 1);
    trophy_overlay_configure_from_env();
    /* Disabling notifications must not be required for recording; the queue
     * simply stays silent. */
    trophy_overlay_enqueue(&notice);

    puts("Trophy pack (6 langs, zero double-question), metadata and overlay queue checks passed");
    return 0;
}
