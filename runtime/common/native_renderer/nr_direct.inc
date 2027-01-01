// Direct draws: included at the end of the engine's copy, because it hands its result to the same backend calls.
// The first draw of a material in a frame goes the RSX way and its preparation is kept. Later draws with the same native
// state skip the preparation: programs, pipeline key, textures, samplers, render state, targets. Nothing is assumed about
// the state: its identity comes from the list's player (nr_material). In each new frame nr_renew checks what can change behind an
// equal state: target slots, texture contents and the bytes of both programs.
#include "nr_list.h"
static void sink_end_rsx(void* user, const rsx_dispatch* r);
#define NR_BLOCKS 4096u
typedef struct {
    u64 id; u32 frame, epoch; int ok, opaque;
    rsx_vertex_layout_plan layout; rsx_be_render_state rs; rsx_dsp_surface sf;
    u32 pipeline, tex_mask, targets[RSX_BE_MAX_COLOR_TARGETS], n_targets, zslot, fp_n, fp_bytes, sc[4], stencil;
    u32 textures[RSX_BE_MAX_TEXTURES]; rsx_be_sampler_desc samplers[RSX_BE_MAX_TEXTURES];
    float tail[8 + RSX_VP_POINT_SIZE_ROW_FLOATS], alpha[4], bounds[2], blend[4], slope, units;
    const u8* fp; u16 fp_at[RSX_FP_MAX_INLINE_CONSTANTS]; u32 fp_size, vp_start, vp_n; u8* code;   // code: both programs as prepared
#ifdef __ANDROID__
    u8 prog[sizeof s_cur_prog];                          // what the phone engine's view and alpha tests look at
#endif
} nr_block;
static nr_block* nr_b[NR_BLOCKS]; static nr_block* nr_keep;      // nr_keep: to be filled by the RSX path's preparation
static u64 nr_n[8];
static u32 nr_why[8]; static u64 nr_cpu[2], nr_cpu_n[2];
enum { NRD_DRAWS, NRD_OPAQUE, NRD_DIRECT, NRD_FIRST, NRD_NOVERT, NRD_CHECKED, NRD_WRONG, NRD_OTHER };

static void nr_fill(nr_block* b, const rsx_vertex_layout_plan* layout, const rsx_be_render_state* rs, const rsx_dsp_surface* sf,
                    u32 pipeline, int fixed, u32 tex_mask, u32 vtex_mask, const u32* textures, const rsx_be_sampler_desc* samplers,
                    const u32* targets, u32 n_targets, u32 zslot, const float* xf, rsx_topology topology)
{
    b->ok = 0; b->frame = g.frames; b->epoch = nr_epoch; b->opaque = !rs->blend_enable && !rs->alpha_test_enable;
    if (fixed || vtex_mask || s_dbz.unit || rs->depth_bounds_test || g.opt_wcb || g.opt_wdb || g.vc_verify || topology != RSX_TOPOLOGY_TRIANGLES) { nr_why[0]++; return; }
    for (u32 m = tex_mask; m; m &= m - 1u) {             // a texture that is also a target needs copies in order: RSX path
        rsx_dsp_texture t; eng_get_texture((u32)__builtin_ctz(m), &t);
        for (u32 i = 0; i < g.n_surfaces; i++) if (g.surfaces[i].handle && g.surfaces[i].location == t.location && g.surfaces[i].offset == t.offset) { nr_why[1]++; return; }
        for (u32 i = 0; i < g.n_zdepths; i++) if (g.zdepths[i].location == t.location && g.zdepths[i].offset == t.offset) { nr_why[2]++; return; }
    }
    const u8 *vp, *fp; u32 vn, fn;
    if (!eng_guest_programs(&vp, &vn, &fp, &fn)) { nr_why[3]++; return; }
    { u32 loc = 0; const u32 off = rsx_dsp_fragment_program(&g.rsx, &loc); if (eng_tiled(loc, off, ENG_FP_MAX_BYTES)) { nr_why[4]++; return; } }
    b->fp = fp; b->fp_n = 0;
    for (u32 o = 0; o + 16 <= fn;) {                     // where the program keeps its constants
        const u32 w0 = rsx_fp_read_word(fp + o), w1 = rsx_fp_read_word(fp + o + 4), w2 = rsx_fp_read_word(fp + o + 8), w3 = rsx_fp_read_word(fp + o + 12); o += 16;
        if ((w1 >> 0 & 3) == 2 || (w2 >> 0 & 3) == 2 || (w3 >> 0 & 3) == 2) { b->fp_at[b->fp_n++] = (u16)o; o += 16; }
        if (w0 & 1u) break;
    }
    if (b->fp_n != g.fp_constants.count) { nr_why[5]++; return; }
#ifdef __ANDROID__
    memcpy(b->prog, &s_cur_prog, sizeof s_cur_prog);
#endif
    b->layout = *layout; b->rs = *rs; b->sf = *sf; b->pipeline = pipeline; b->tex_mask = tex_mask; b->n_targets = n_targets; b->zslot = zslot;
    memcpy(b->targets, targets, sizeof b->targets); memcpy(b->textures, textures, sizeof b->textures); memcpy(b->samplers, samplers, sizeof b->samplers);
    memcpy(b->tail, xf, 32); eng_point_row(b->tail + 8);
    b->fp_bytes = ((b->fp_n ? b->fp_n : 1u) + 1u) * 16u;
    b->alpha[0] = rsx_fp_alpha_ref(rs->alpha_ref_raw, rs->alpha_ref_format);
    { const u32 win = rsx_dsp_reg(&g.rsx, 0x1D88); b->alpha[1] = win >> 12 & 15 ? (float)(win & 0xFFF) : 0.0f; b->alpha[2] = win >> 16 & 15 ? -0.5f : 0.0f; b->alpha[3] = 0.0f; }
    eng_scissor_rect(sf, g.surfaces[targets[0]].w, g.surfaces[targets[0]].h, b->sc);
    b->stencil = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_REF) & 0xFFu;
    { const u32 lo = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MIN), hi = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MAX); memcpy(&b->bounds[0], &lo, 4); memcpy(&b->bounds[1], &hi, 4); }
    { const u32 c = rsx_dsp_reg(&g.rsx, M_BLEND_COLOR), c2 = rsx_dsp_reg(&g.rsx, M_BLEND_COLOR2); float* k = b->blend;
      if (rs->rt_fp16) { k[0] = (float)(c & 0xFFFF) / 65535.0f; k[1] = (float)(c >> 16) / 65535.0f; k[2] = (float)(c2 & 0xFFFF) / 65535.0f; k[3] = (float)(c2 >> 16) / 65535.0f; }
      else { k[0] = (float)(c >> 16 & 255) / 255.0f; k[1] = (float)(c >> 8 & 255) / 255.0f; k[2] = (float)(c & 255) / 255.0f; k[3] = (float)(c >> 24) / 255.0f; } }
    b->slope = b->units = 0.0f;
    if (eng_poly_offset_on() && (rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_FILL) & 1u)) { const u32 f = rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_FACTOR), v = rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_BIAS);
        memcpy(&b->slope, &f, 4); memcpy(&b->units, &v, 4); if (b->slope != b->slope) b->slope = 0.0f; if (b->units != b->units) b->units = 0.0f; }
    free(b->code); b->code = malloc(vn * 16u + fn); if (!b->code) return;
    memcpy(b->code, vp, vn * 16u); memcpy(b->code + vn * 16u, fp, fn); b->vp_n = vn; b->vp_start = rsx_dsp_vp_start(&g.rsx); b->fp_size = fn;
    b->ok = 1;
}

// A material kept from an earlier frame: 1 when its preparation still holds. Textures go through the cache, which looks at their bytes.
static int nr_renew(nr_block* b)
{
    if (!b->ok || b->epoch != nr_epoch) return 0;
    if (rsx_dsp_vp_start(&g.rsx) != b->vp_start || memcmp(g.rsx.vp + b->vp_start * 4, b->code, b->vp_n * 16u)) return 0;
    const u8* was = b->code + b->vp_n * 16u; u32 at = 0;  // the fragment program, without the constants inside it
    for (u32 i = 0; i <= b->fp_n; i++) { const u32 end = i < b->fp_n ? b->fp_at[i] : b->fp_size; if (end > at && memcmp(b->fp + at, was + at, end - at)) return 0; at = end + 16u; }
    u32 t[RSX_BE_MAX_COLOR_TARGETS]; if (eng_current_target_set(t) != b->n_targets || memcmp(t, b->targets, b->n_targets * 4u)) return 0;
    if (eng_zdepth_get(b->sf.zeta_location, b->sf.zeta_offset, b->sf.clip_w, b->sf.clip_h) != b->zslot) return 0;
    for (u32 m = b->tex_mask; m; m &= m - 1u) {
        const u32 u = (u32)__builtin_ctz(m); rsx_dsp_texture x; eng_get_texture(u, &x);
        b->textures[u] = eng_texture_slot(x.location, x.offset, x.format, x.width, x.height, x.mipmaps, x.pitch, (int)x.cubemap, x.remap & 0xFFFFu, (x.dimension == 3 && !x.cubemap) ? x.depth : 1u);
    }
    if (b->epoch != nr_epoch) return 0;
    b->frame = g.frames; return 1;
}

// 1 when it drew. dry: only the backend calls, none of the engine's bookkeeping.
static int nr_direct(nr_block* b, int dry)
{
    eng_arena_reset();
    rsx_vc_key ik, vk; int keyed, ranged;
    if (!g.be->draw_cached || !g.be->commit_serial || !eng_vc_index_key(g.rsx.current_primitive, &b->layout, &ik)) return 0;
    rsx_vc_entry* e = eng_vc_lookup(ik, &b->layout, &vk, &keyed, &ranged);
    if (!e || !e->n_draw || (b->zslot != ENG_INVALID && !g.zdepths[b->zslot].cleared) || g.fp_cb_cap < b->fp_bytes) return 0;
#ifdef __ANDROID__
    memcpy(&s_cur_prog, b->prog, sizeof s_cur_prog); rsx_draw_engine_out_of_view = 0;
    if (eng_draw_out_of_view(e, b->tail, !b->rs.depth_clamp)) {
        if (dry) return 1;
        eng_pass_note(b->targets, b->n_targets); rsx_vc_touch(e, e->last_serial, g.frames); g.guest_draws++;
        if (b->rs.color_mask) eng_surfaces_wrote(b->targets, b->n_targets);
        if (b->zslot != ENG_INVALID && b->rs.depth_test && b->rs.depth_write) { g.zdepths[b->zslot].had_write = 1; eng_zdepth_wrote(b->zslot, &b->sf); }
        return 1;
    }
#endif
    const u32 blocks = s_const_blocks;
    for (u32 m = s_const_blocks & 0xFFFFu; m; m &= m - 1u) { const u32 i = (u32)__builtin_ctz(m); memcpy(g.vp_cb + i * 512u, g.rsx.constants[i * 32u], 512u); }
    s_const_blocks = dry ? blocks : 0;
    memcpy(g.vp_cb + RSX_DSP_NUM_CONSTANTS * 16u, b->tail, sizeof b->tail);
    if (!b->fp_n) memset(g.fp_cb, 0, 16);
    for (u32 i = 0; i < b->fp_n; i++) for (u32 c = 0; c < 4; c++) { const u32 v = rsx_fp_sanitize_constant_word(rsx_fp_read_word(b->fp + b->fp_at[i] + 4 * c)); memcpy(g.fp_cb + 16 * i + 4 * c, &v, 4); }
    memcpy(g.fp_cb + b->fp_bytes - 16u, b->alpha, 16);
    if (!dry) eng_pass_note(b->targets, b->n_targets);
    u32 h[RSX_BE_MAX_COLOR_TARGETS], none[RSX_BE_MAX_VERTEX_TEXTURES] = {0}; rsx_be_sampler_desc nos[RSX_BE_MAX_VERTEX_TEXTURES]; memset(nos, 0, sizeof nos);
    for (u32 i = 0; i < b->n_targets; i++) h[i] = g.surfaces[b->targets[i]].handle;
    const rsx_draw_backend* be = g.be; void* u = be->user;
    be->bind_targets(u, h, b->n_targets, b->zslot != ENG_INVALID ? g.zdepths[b->zslot].handle : 0);
    be->bind_pipeline(u, b->pipeline);
    be->bind_vs_constants(u, g.vp_cb, ENG_VP_CB_BYTES);
    be->bind_ps_constants(u, g.fp_cb, b->fp_bytes);
    be->bind_textures(u, b->textures, b->samplers, b->tex_mask);
    be->bind_vertex_textures(u, none, nos, 0);
    be->set_viewport(u, 0.0f, 0.0f, b->sf.clip_w ? (float)b->sf.clip_w : (float)g.width, b->sf.clip_h ? (float)b->sf.clip_h : (float)g.height);
    be->set_scissor(u, b->sc[0], b->sc[1], b->sc[2], b->sc[3]);
    be->set_stencil_ref(u, b->stencil);
    if (be->set_depth_bounds) be->set_depth_bounds(u, b->bounds[0], b->bounds[1]);
    if (be->set_blend_color) be->set_blend_color(u, b->blend);
    if (be->set_depth_bias) be->set_depth_bias(u, b->slope, b->units, b->sf.depth_format == 1u ? 16u : 24u);
#ifdef __ANDROID__
    if (be->set_opaque_units) be->set_opaque_units(u, b->rs.blend_enable && b->n_targets == 1u ? eng_opaque_units(e->w_one) : ENG_INVALID);
#endif
    be->draw_cached(u, (rsx_topology)e->topology, e->chunk, e->offset, e->n_verts, e->stride, e->ib_off, e->indexed ? e->n_draw : 0);
    if (dry) return 1;
    u64 done = 0; rsx_vc_touch(e, be->commit_serial(u, &done), g.frames);
    g.guest_draws++;
    if (b->rs.color_mask) eng_surfaces_wrote(b->targets, b->n_targets);
    if (b->zslot != ENG_INVALID && b->rs.depth_test && b->rs.depth_write) { g.zdepths[b->zslot].had_write = 1; eng_zdepth_wrote(b->zslot, &b->sf); }
    return 1;
}

// Check mode: a backend that writes down every call. The direct path runs first without drawing, then the RSX path draws.
typedef struct { u32 n; struct { const char* what; u64 h; } c[24]; } nr_calls;
static nr_calls nr_c[2]; static int nr_dry; static const rsx_draw_backend* nr_real; static rsx_draw_backend nr_spy;
static u64 nr_hash(const void* p, size_t n, u64 h) { const u8* b = p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull; return h; }
static void nr_log(const char* what, u64 h) { nr_calls* c = &nr_c[nr_dry]; if (c->n < 24) { c->c[c->n].what = what; c->c[c->n++].h = h; } }
#define NR_SPY(name, params, args, hash) static void spy_##name params { u64 h = 14695981039346656037ull; hash; nr_log(#name, h); if (!nr_dry) nr_real->name args; }
#define H_(p, n) h = nr_hash(p, n, h)
NR_SPY(bind_targets, (void* u, const u32* s, u32 n, u32 d), (u, s, n, d), (H_(s, n * 4), H_(&n, 4), H_(&d, 4)))
NR_SPY(bind_pipeline, (void* u, u32 p), (u, p), H_(&p, 4))
NR_SPY(bind_vs_constants, (void* u, const void* d, u32 n), (u, d, n), H_(d, n))
NR_SPY(bind_ps_constants, (void* u, const void* d, u32 n), (u, d, n), H_(d, n))
NR_SPY(bind_textures, (void* u, const u32* t, const rsx_be_sampler_desc* s, u32 m), (u, t, s, m), (H_(t, 4 * RSX_BE_MAX_TEXTURES), H_(s, sizeof *s * RSX_BE_MAX_TEXTURES), H_(&m, 4)))
NR_SPY(bind_vertex_textures, (void* u, const u32* t, const rsx_be_sampler_desc* s, u32 m), (u, t, s, m), (H_(t, 4 * RSX_BE_MAX_VERTEX_TEXTURES), H_(&m, 4)))
NR_SPY(set_viewport, (void* u, float x, float y, float w, float z), (u, x, y, w, z), (H_(&x, 4), H_(&y, 4), H_(&w, 4), H_(&z, 4)))
NR_SPY(set_scissor, (void* u, u32 x, u32 y, u32 w, u32 z), (u, x, y, w, z), (H_(&x, 4), H_(&y, 4), H_(&w, 4), H_(&z, 4)))
NR_SPY(set_stencil_ref, (void* u, u32 r), (u, r), H_(&r, 4))
NR_SPY(set_depth_bounds, (void* u, float a, float b), (u, a, b), (H_(&a, 4), H_(&b, 4)))
NR_SPY(set_blend_color, (void* u, const float k[4]), (u, k), H_(k, 16))
NR_SPY(set_depth_bias, (void* u, float s, float n, u32 b), (u, s, n, b), (H_(&s, 4), H_(&n, 4), H_(&b, 4)))
NR_SPY(draw, (void* u, rsx_topology t, const void* v, u32 n, u32 s, const u32* i, u32 k), (u, t, v, n, s, i, k), (H_(&n, 4), H_(&k, 4)))
NR_SPY(draw_cached, (void* u, rsx_topology t, u32 c, u32 o, u32 n, u32 s, u32 i, u32 k), (u, t, c, o, n, s, i, k), (H_(&t, sizeof t), H_(&c, sizeof c), H_(&o, 4), H_(&n, 4), H_(&s, 4), H_(&i, 4), H_(&k, 4)))
#ifdef __ANDROID__
NR_SPY(set_opaque_units, (void* u, u32 m), (u, m), H_(&m, 4))
#endif
static void nr_spy_on(void)
{
    nr_real = g.be; nr_spy = *g.be;
#define ON(f) if (nr_real->f) nr_spy.f = spy_##f
    ON(bind_targets); ON(bind_pipeline); ON(bind_vs_constants); ON(bind_ps_constants); ON(bind_textures); ON(bind_vertex_textures); ON(set_viewport); ON(set_scissor);
    ON(set_stencil_ref); ON(set_depth_bounds); ON(set_blend_color); ON(set_depth_bias); ON(draw); ON(draw_cached);
#ifdef __ANDROID__
    ON(set_opaque_units);
#endif
}
static int nr_check(nr_block* b, void* user, const rsx_dispatch* r, int in, u32 now)      // draws the RSX way; 1 when both could be compared
{
    if (!nr_real) nr_spy_on();
    nr_c[0].n = nr_c[1].n = 0; nr_dry = 1; g.be = &nr_spy; const int would = nr_direct(b, 1); nr_dry = 0;
    sink_end_rsx(user, r); g.be = nr_real; if (!would) return 0;
    nr_n[NRD_CHECKED] += in; const char* bad = nr_c[0].n != nr_c[1].n ? "number of calls" : NULL;
    for (u32 i = 0; !bad && i < nr_c[0].n; i++) if (nr_c[0].c[i].h != nr_c[1].c[i].h || nr_c[0].c[i].what != nr_c[1].c[i].what) bad = nr_c[0].c[i].what;
    if (bad) { nr_n[NRD_WRONG] += in; static u32 logs; if (logs++ < 60) fprintf(stderr, "[nr] %s differs (%u and %u calls) at frame %u\n", bad, nr_c[1].n, nr_c[0].n, now); }
    return 1;
}
static u32 nr_pf[2]; static int nr_hash_ok; static u64 nr_lc[8]; static u32 nr_sdraw[1];
static void nr_list_report(void)
{
    const char* p = getenv("NR_DIRECT_OUT"); FILE* f = p ? fopen(p, "w") : NULL; if (!f) return;
    for (int i = 0; i < 2; i++) if (nr_cpu_n[i]) fprintf(f, "%s frames %" PRIu64 " rsx_thread_ms %.4f game_thread_ms %.4f\n", i ? "native" : "original", nr_cpu_n[i], nr_cpu[i] / 1e6 / nr_cpu_n[i], nr_ls.frames[i] ? nr_ls.cpu[i] / 1e6 / nr_ls.frames[i] : 0.0);
    fprintf(f, "calls %" PRIu64 " kept_original %" PRIu64 " markers %" PRIu64 " joined %" PRIu64 " list_words %" PRIu64 " foreign_thread %" PRIu64 "\n", nr_ls.calls, nr_ls.kept_original, nr_ls.markers, nr_ls.joined, nr_ls.words, nr_ls.foreign);
    fprintf(f, "played ops %" PRIu64 " draws %" PRIu64 " unmapped %" PRIu64 "\nchecked calls %" PRIu64 " registers %" PRIu64 " constants %" PRIu64 " program %" PRIu64 " draw_or_pixel %" PRIu64 "\nmemory checked %" PRIu64 " wrong %" PRIu64 " unexpected %" PRIu64 "\n", nr_lc[4], nr_lc[7], nr_lc[5], nr_lc[0], nr_lc[1], nr_lc[2], nr_lc[3], nr_lc[6], nr_ls.fx, nr_ls.fx_bad, nr_ls.stray);
    fprintf(f, "draws %" PRIu64 " direct %" PRIu64 " first_in_frame %" PRIu64 " vertices_not_cached %" PRIu64 " other %" PRIu64 "\nvulkan calls checked %" PRIu64 " wrong %" PRIu64 "\n", nr_n[NRD_DRAWS], nr_n[NRD_DIRECT], nr_n[NRD_FIRST], nr_n[NRD_NOVERT], nr_n[NRD_OTHER], nr_n[NRD_CHECKED], nr_n[NRD_WRONG]);
    if (nr_on == 8) { extern void nr_list_stray(FILE*); nr_list_stray(f); }
    fclose(f);
}
static void nr_list_sink(void* user, const rsx_dispatch* r)
{
    static u32 A, B, frame = ~0u, said; static int st; if (!st) { st = 1; const char* e = getenv("NR_A"); A = e ? atoi(e) : 0; e = getenv("NR_B"); B = e ? atoi(e) : ~0u; }
    const u32 now = cellGcm_flip_request_count(); const int in = now >= A && now < B;
    if (g.frames != frame) {
        static u64 was; const u64 c = nr_on == 7 ? 0 : nr_cpu_ns(); const int had = nr_on == 10 ? (int)(frame >> 3 & 1) : nr_pf[frame & 1] == frame + 1;
        if (in && frame != ~0u && g.frames == frame + 1) { nr_cpu[had] += c - was; nr_cpu_n[had]++; }
        if (!had && nr_pf[g.frames & 1] != g.frames + 1) nr_hash_ok = 0;         // frames without the list: nobody followed the state
        was = c; frame = g.frames;
    }
    if (nr_on != 7 && now >= said && (in || now < B + 600)) { said = now + 600; nr_list_report(); }
    nr_n[NRD_DRAWS] += in; nr_sdraw[0] = g.rsx.current_primitive;
    if (nr_on == 8 || nr_last != NR_BY_MESH || !dc.n_packets || !dc.fetch_ok || !dc.n_idx || dc.n_arr || dc.n_immediate || dc.inl_bytes) { nr_n[NRD_OTHER] += in; sink_end_rsx(user, r); return; }
    nr_block** at = &nr_b[nr_material * 0x9E3779B97F4A7C15ull >> 52]; if (!*at) *at = calloc(1, sizeof **at); nr_block* b = *at;
    if (b && b->id == nr_material && ((b->frame == g.frames && b->epoch == nr_epoch) || nr_renew(b))) {
        if (b->ok && nr_on == 11) { if (!nr_check(b, user, r, in, now)) nr_n[NRD_NOVERT] += in; return; }
        if (b->ok && nr_direct(b, 0)) { nr_n[NRD_DIRECT] += in; return; }
        nr_n[b->ok ? NRD_NOVERT : NRD_OTHER] += in;
    } else if (b) { nr_n[NRD_FIRST] += in; b->id = nr_material; b->ok = 0; b->frame = 0xFFFFFFFFu; nr_keep = b; }
    sink_end_rsx(user, r); nr_keep = NULL;
}

static void sink_end(void* user, const rsx_dispatch* r) { if (nr_on) nr_list_sink(user, r); else sink_end_rsx(user, r); }
