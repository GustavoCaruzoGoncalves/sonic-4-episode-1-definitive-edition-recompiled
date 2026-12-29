/* The button pictures of the game, shown for the controller in use: included by rsx_draw_engine.c
 * of each platform, right before eng_texture_upload. */
#include "glyphs.h"

/* glyph_epoch() of the picture eng_texture_upload just made, 0 when it was not a button picture. */
static u32 s_glyph_upload;
/* 1 when L1 or R1 is on that picture. */
static u32 s_glyph_shoulders;

/* The texture as the controller in use has it, or 0 to upload the original. */
static u32 eng_glyph_upload(const rsx_tex_level* l0, const u8* src, u32 fmt, u32 remap)
{
    const rsx_tex_layout* tl = &l0->tl;
    const int bc3 = tl->fmt == RSX_TEXFMT_BC3;
    s_glyph_upload = 0;
    s_glyph_shoulders = 0;
    if ((!bc3 && tl->fmt != RSX_TEXFMT_R8G8B8A8) || !glyph_prompt_size(l0->w, l0->h) ||
        !eng_staging_reserve(tl->dst_row_bytes * tl->rows)) return 0;
    rsx_texture_decode(g.tex_staging, tl->dst_row_bytes, src + l0->offset, l0->w, l0->h, tl, rsx_texture_argb_is_rgba());
    u8 lanes[4];
    rsx_texture_component_remap(remap, fmt & 0x9Fu, lanes);
    for (int i = 0; i < 4; i++) if (lanes[i] > 3) lanes[i] = lanes[i] == RSX_REMAP_ONE ? 4 : 5;
    const int prompt = glyph_prompt_match(g.tex_staging, tl->dst_row_bytes, l0->w, l0->h, bc3, lanes);
    if (!prompt) return 0;
    s_glyph_shoulders = (u32)glyph_prompt_shoulders(prompt);
    s_glyph_upload = glyph_epoch();     /* before drawing: a change meanwhile draws it once more */
    const u8* px;
    u32 w, h;
    if (!glyph_prompt_draw(prompt, g.tex_staging, tl->dst_row_bytes, l0->w, l0->h, bc3, lanes, &px, &w, &h)) return 0;
    /* A plain A8R8G8B8 with the crossbar already applied. */
    const u32 handle = g.be->texture_create(g.be->user, RSX_BE_FMT_R8G8B8A8, w, h, 1, 1, 0xAAE4u, 0xA5u);
    if (handle) g.be->texture_upload(g.be->user, handle, 0, 0, w, h, px, w * 4u, h);
    return handle;
}
