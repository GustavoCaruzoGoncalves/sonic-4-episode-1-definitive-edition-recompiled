/* Included by rsx_draw_engine.c, before eng_texture_slot. See texture_ahead.h. */
#include "texture_ahead.h"

/* Time of a frame spent on it: little while playing, more while a loading screen is up. */
#define TEXTURE_AHEAD_NS          1500000ull
#define TEXTURE_AHEAD_LOADING_NS  4000000ull
#define TEXTURE_AHEAD_LOADING     40u        /* draws of a frame; an act has hundreds */
#define TEXTURE_AHEAD_WAIT        3u         /* frames until the bytes have surely arrived */

static struct { texture_ahead t; u32 since; } s_ahead[2048];
static u32 s_ahead_head, s_ahead_count, s_ahead_made, s_ahead_seen, s_ahead_freed;
static int s_ahead_making;                   /* eng_texture_slot is called from here, not by a draw */

static u32 eng_texture_slot(u32 location, u32 offset, u32 fmt, u32 w, u32 h,
                            u32 levels, u32 pitch, int cube, u32 remap, u32 depth);

/* First draw of a texture: remember its name for the next time it is loaded. */
static void eng_texture_drawn(u32 location, u32 offset, u32 span, u32 fmt, u32 w, u32 h, u32 levels)
{
    const u8* const p = texture_ahead_on() ? eng_guest_ptr(NULL, location, offset, span) : NULL;
    if (p) texture_ahead_drawn(texture_ahead_name(p, span, fmt, w, h, levels));
}

static u32 eng_be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* The game put this texture where older ones were: they can never be drawn again. Kept, they
 * would fill the memory with every act played. */
static void eng_textures_replaced(u32 location, u32 offset, u32 span, u32 fmt, u32 w, u32 h)
{
    for (u32 i = 0; i < g.n_textures;) {
        eng_texture* const e = &g.textures[i];
        const u32 size = e->location != location || e->depth > 1 ? 0
            : eng_texture_span(e->format, e->width, e->height, e->levels, e->pitch, (int)e->cubemap);
        if (!size || e->offset >= offset + span || offset >= e->offset + size ||
            (e->offset == offset && e->format == fmt && e->width == w && e->height == h)) { i++; continue; }
        const u32 old = e->handle;
        *e = g.textures[--g.n_textures];
        memset(&g.textures[g.n_textures], 0, sizeof *e);     /* a new entry is looked up before it is filled in */
        eng_texture_let_go(old);                             /* a copy elsewhere may still use the picture */
        s_ahead_freed++;
    }
}

static void eng_textures_ahead(void)
{
    enum { ROOM = sizeof s_ahead / sizeof *s_ahead };
    if (!texture_ahead_on() || !vm_base) return;
    const int loading = g.guest_draws < TEXTURE_AHEAD_LOADING;
    if (g.frames % 512u == 0) texture_ahead_save();
    while (s_ahead_count < ROOM) {
        const u32 at = (s_ahead_head + s_ahead_count) % ROOM;
        if (!texture_ahead_take(&s_ahead[at].t)) break;
        s_ahead[at].since = g.frames;
        s_ahead_count++;
    }
    if (!s_ahead_count) return;
    const unsigned long long start = eng_churn_now_ns();
    const unsigned long long room = loading ? TEXTURE_AHEAD_LOADING_NS : TEXTURE_AHEAD_NS;
    while (s_ahead_count && g.frames - s_ahead[s_ahead_head].since >= TEXTURE_AHEAD_WAIT) {
        const texture_ahead t = s_ahead[s_ahead_head].t;
        s_ahead_head = (s_ahead_head + 1u) % ROOM;
        s_ahead_count--;
        s_ahead_seen++;
        int same = 1;                     /* the game may have dropped it already */
        for (u32 i = 0; i < TEXTURE_AHEAD_WORDS; i++) same &= eng_be32(vm_base + t.regs + i * 4u) == t.word[i];
        const u32 layout = t.word[1], fmt = layout >> 8 & 0xFFu, levels = layout >> 16, w = t.word[3] >> 16, h = t.word[3] & 0xFFFFu;
        const u32 location = (layout & 3u) == 2u ? RSX_LOCATION_MAIN : RSX_LOCATION_LOCAL, offset = t.word[0] & 0x7FFFFFFFu;
        const u32 pitch = t.word[4] & 0xFFFFFu, plain = !(layout >> 2 & 1u) && (layout >> 4 & 0xFu) != 3u;    /* no cube, no volume */
        const u32 span = same && plain && w && h ? eng_texture_span(fmt, w, h, levels, pitch, 0) : 0;
        const u8* const p = span ? eng_guest_ptr(NULL, location, offset, span) : NULL;
        if (p) {
            eng_textures_replaced(location, offset, span, fmt, w, h);
            const int known = texture_ahead_known(texture_ahead_name(p, span, fmt, w, h, levels));
            if (texture_ahead_on() > 1)
                fprintf(stderr, "[ahead] frame=%u draws=%u left=%u known=%d %08X fmt=%02X %ux%u levels=%u\n",
                        g.frames, g.guest_draws, s_ahead_count, known, offset, fmt, w, h, levels);
            if (known) {
                s_ahead_making = 1;
                eng_texture_slot(location, offset, fmt, w, h, levels, pitch, 0, t.word[2] & 0xFFFFu, 1u);
                s_ahead_making = 0;
                s_ahead_made++;
            }
        }
        if (eng_churn_now_ns() - start >= room) break;
    }
    if (!s_ahead_count) {
        u32 pictures = 0;
        for (u32 i = 0; i < g.n_textures; i++) {
            u32 k = 0;
            while (k < i && g.textures[k].handle != g.textures[i].handle) k++;
            pictures += k == i;
        }
        fprintf(stderr, "[rsx engine] textures: %u loaded by the game, %u made ahead, %u old ones freed, %u kept as %u pictures\n",
                s_ahead_seen, s_ahead_made, s_ahead_freed, g.n_textures, pictures);
    }
}
