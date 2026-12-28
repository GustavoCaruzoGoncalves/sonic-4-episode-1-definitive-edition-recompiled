/* Checks for the original TROPHY.TRP parser, the supplementary translations and
 * the notification queue. Run it through tools/test_trophies.py, which also
 * compares the TEXT lines printed here with the source files.
 * SONIC4_TROPHY_TRP: the pack. TROPHY_DATA_DIR: launcher/data. */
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
    return forced ? forced : "";
}

static void dump(const char* lang, const TrophyPack* p)
{
    for (int i = 0; i < p->count; i++)
        printf("TEXT\t%s\t%d\t%s\t%s\n", lang, p->trophies[i].id, p->trophies[i].name, p->trophies[i].detail);
}

static void put(const char* path, const char* text)
{
    FILE* f = fopen(path, "wb");
    assert(f && fwrite(text, 1, strlen(text), f) == strlen(text));
    assert(fclose(f) == 0);
}

/* Loads `lang` with a supplement holding `json`; the caller frees the pack. */
static void load_with(const char* trp, const char* lang, const char* json, TrophyPack* p)
{
    put("supplement.json", json);
    memset(p, 0, sizeof *p);
    setenv("SONIC4_TROPHY_LANG", lang, 1);
    setenv("SONIC4_TROPHY_SUPPLEMENTARY", "supplement.json", 1);
    assert(trophy_pack_load_trp(trp, lang, p));
    assert(p->count == 12);
    unlink("supplement.json");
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
        dump(langs[li], &pack);
        trophy_pack_free(&pack);
    }

    const char* data = getenv("TROPHY_DATA_DIR");
    const char* extra[] = { "pt-BR", "pt-PT", "ko", "zh-CN", "zh-TW", "ru", "nl", "pl", "tr", "uk" };
    assert(data);
    for (size_t si = 0; si < sizeof(extra) / sizeof(extra[0]); ++si) {
        char file[1024];
        snprintf(file, sizeof file, "%s/trophy_%s.json", data, extra[si]);
        assert(access(file, R_OK) == 0);
        memset(&pack, 0, sizeof pack);
        setenv("SONIC4_TROPHY_LANG", extra[si], 1);
        setenv("SONIC4_TROPHY_SUPPLEMENTARY", file, 1);
        assert(trophy_pack_load_trp(path, extra[si], &pack));
        assert(pack.count == 12);
        dump(extra[si], &pack);
        trophy_pack_free(&pack);
    }

    /* Compact JSON, escapes, and "id" after the texts. */
    load_with(path, "ko", "{\"trophies\":[{\"name\":\"A \\\"q\\\" \\u00e9\",\"detail\":\"d1\",\"id\":3}]}", &pack);
    assert(strcmp(pack.trophies[3].name, "A \"q\" \xC3\xA9") == 0);
    assert(strcmp(pack.trophies[3].detail, "d1") == 0);
    assert(strcmp(pack.trophies[0].name, "The Story Begins") == 0); /* not listed: English */
    trophy_pack_free(&pack);

    /* A list cut short is refused as a whole: never half of one language. */
    load_with(path, "ko", "{\"trophies\":[{\"id\":0,\"name\":\"X\",\"detail\":\"Y\"},{\"id\":1,\"name\":\"Z", &pack);
    assert(strcmp(pack.trophies[0].name, "The Story Begins") == 0);
    assert(strcmp(pack.trophies[1].name, "Crush Dr. Eggman") == 0);
    trophy_pack_free(&pack);

    /* A supplement never replaces the original text of a native language. */
    load_with(path, "ja", "{\"trophies\":[{\"id\":0,\"name\":\"X\",\"detail\":\"Y\"}]}", &pack);
    assert(strcmp(pack.trophies[0].name, "物語の幕開け") == 0);
    trophy_pack_free(&pack);

    /* A damaged or missing TRP is an error, not an empty pack. */
    put("bad.trp", "not a trophy pack");
    memset(&pack, 0, sizeof pack);
    assert(!trophy_pack_load_trp("bad.trp", "en", &pack) && !pack.loaded);
    assert(!trophy_pack_load_trp("absent.trp", "en", &pack) && !pack.loaded);
    unlink("bad.trp");

    /* Exercise fallback for unknown language and missing/invalid supplements. */
    memset(&pack, 0, sizeof pack);
    setenv("SONIC4_TROPHY_LANG", "xx", 1);
    setenv("SONIC4_TROPHY_SUPPLEMENTARY", "does-not-exist-trophy.json", 1);
    assert(trophy_pack_load_trp(path, "xx", &pack));
    assert(pack.count == 12);
    assert(strcmp(pack.trophies[0].name, "The Story Begins") == 0);
    trophy_pack_free(&pack);

    load_with(path, "ko", "{ invalid", &pack);
    assert(strcmp(pack.trophies[0].name, "The Story Begins") == 0);
    trophy_pack_free(&pack);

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

    puts("Trophy pack, supplements, fallback and overlay queue checks passed");
    return 0;
}
