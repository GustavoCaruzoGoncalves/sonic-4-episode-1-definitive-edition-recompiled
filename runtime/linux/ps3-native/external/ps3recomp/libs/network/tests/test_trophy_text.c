/* Draws the notification of all 12 trophies in one language, the way the game
 * does, and writes them as one picture. Run through tools/test_trophy_text.py.
 * argv: <TROPHY.TRP> <language> <out.ppm>. Environment: as set by the launcher. */
#include "../trophy_overlay.c"
#include "../trophy_pack.h"

#include <assert.h>

int main(int argc, char** argv)
{
    enum { W = TROPHY_OVERLAY_W, H = TROPHY_OVERLAY_H };
    static TrophyPack pack;
    static unsigned char px[W * H * 4], bare[W * H * 4];
    FILE* out;
    int i, slide;
    float alpha;
    assert(argc == 4);
    assert(trophy_pack_load_trp(argv[1], argv[2], &pack) && pack.count == 12);
    assert(tt_ready());
    out = fopen(argv[3], "wb");
    assert(out);
    fprintf(out, "P6 %d %d 255\n", W, H * 12);
    for (i = 0; i < 12; i++) {
        const TrophyPackEntry* e = &pack.trophies[i];
        TrophyOverlayNotice n;
        int p, differ = 0;
        memset(&n, 0, sizeof n);
        n.trophy_id = e->id; n.grade = e->grade;
        n.icon_rgba = e->icon_rgba; n.icon_w = e->icon_w; n.icon_h = e->icon_h;
        strcpy(n.name_en, "English");       /* would replace a text without glyphs */
        trophy_overlay_enqueue(&n);
        assert(trophy_overlay_raster(bare, W, H, &slide, &alpha));
        g.showing = 0; g.count = 0; g.head = 0;
        snprintf(n.name, sizeof n.name, "%s", e->name);
        snprintf(n.detail, sizeof n.detail, "%s", e->detail);
        assert(tt_covers(n.name) && tt_covers(n.detail));
        trophy_overlay_enqueue(&n);
        assert(trophy_overlay_raster(px, W, H, &slide, &alpha));
        g.showing = 0; g.count = 0; g.head = 0;
        for (p = 0; p < W * H; p++) {
            const int d = memcmp(px + p * 4, bare + p * 4, 3) != 0, x = p % W, y = p / W;
            differ += d;
            /* The name and the description stay in their own area. */
            if (d) assert(x >= 158 && x < W - 12 && y >= 40 && y < 142);
            fwrite(px + p * 4, 1, 3, out);
        }
        assert(differ > 300);
    }
    assert(!fclose(out));
    puts("ok");
    return 0;
}
