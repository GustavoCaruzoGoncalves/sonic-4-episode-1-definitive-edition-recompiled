/* The Vulkan half of the video thread, on a thread of its own ("video record").
 *
 * The draw engine talks to the Vulkan backend through a table of functions, and nearly all of
 * what it calls for a draw returns nothing. Here those calls become a packet in a ring; the
 * recording thread takes the packets in order and makes the real calls. A call that returns
 * something, or hands over memory the engine will use again, first waits until the ring is
 * empty and then runs on the caller's thread, so the backend never has two callers at once.
 * At most one shown frame is ahead of the recording.
 *
 * Included by rsx_vulkan_backend.c after its table. NX_RECORD_THREAD=1 turns it on, =0 off. */
#pragma once
#include <pthread.h>
static inline u64 nxr_tick(void) { u64 t; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }     /* 19.2 MHz */

enum { NXR_DRAW = 1, NXR_CLEAR_COLOR, NXR_CLEAR_DEPTH, NXR_PRESENT, NXR_TEXTURE_RELEASE, NXR_COLOR_RELEASE, NXR_DEPTH_RELEASE, NXR_WRAP };
#define NXR_BYTES (8u << 20)
#define NXR_WAKE 24u                    /* draws that gather before a sleeping recorder is called */
#define NXR_VS_BLOCK 512u               /* nx_dispatch_run.h: 32 constants */
#define NXR_VS_BLOCKS ((RSX_DSP_NUM_CONSTANTS + 31u) / 32u)
#define NXR_VS_BYTES ((RSX_DSP_NUM_CONSTANTS + 3u) * 16u)
#define NXR_UP(n) (((n) + 15u) & ~15u)

/* A view is named by what it shows and looked up when its draw is recorded: swapping the
 * images of two surfaces (copy swap) gives the views of one to the other, so a handle
 * the video thread kept, or asked for ahead of time, would show the wrong surface. */
#define NXR_VIEW 0x80000000u
#define NXR_VIEWS 512u

typedef struct {
    u32 bytes, op;
    u32 a, b, c, d;                     /* clears, releases, present */
    float f[4];
    u32 rect[4]; u32 has_rect;
    /* a draw */
    u32 rt[RSX_BE_MAX_COLOR_TARGETS], n_rt, depth, pipeline;
    u32 bound;                          /* what was handed over since the last draw: 1 textures, 2 vertex constants, 4 fragment constants */
    u32 tex_mask, vtex_mask, vs_mask, vs_bytes, ps_bytes;
    float vp[4]; u32 sc[4]; u32 stencil; float bounds[2], blend[4], slope, units; u32 depth_bits, opaque;
    u32 topology, chunk, vb_off, n_verts, stride, ib_off, n_index, inline_draw;
} nxr_packet;

#ifndef NX_RECORD_THREAD_DEFAULT
#define NX_RECORD_THREAD_DEFAULT 0
#endif
extern unsigned nx_const_blocks;        /* rsx_draw_engine.c: blocks of g.vp_cb written since the last draw */
static struct {
    const rsx_draw_backend* be;
    rsx_draw_backend proxy;
    u8* ring;
    u64 head __attribute__((aligned(64)));      /* producer: bytes ever written */
    u64 draws, presents;                        /* producer */
    nxr_packet st;                              /* producer: state of the next draw */
    const void* vs; const void* ps;
    u32 tex[RSX_BE_MAX_TEXTURES]; rsx_be_sampler_desc samp[RSX_BE_MAX_TEXTURES];   /* a draw may use the last one's again */
    u32 unsent;
    u64 tail __attribute__((aligned(64)));      /* recorder: bytes free again */
    u64 done;                                   /* recorder: bytes carried out */
    u64 presented, gpu_done;                    /* recorder */
    u32 asleep, waiting;
    struct { u64 serial, draw; } ser[64]; u32 ser_n;
    u8 vsc[NXR_VS_BYTES] __attribute__((aligned(16)));      /* recorder: they stay for draws that change nothing */
    u8 psc[65536] __attribute__((aligned(16)));
    pthread_mutex_t mu; pthread_cond_t work, idle;
    struct { u32 surface, remap, fmt, view; } views[NXR_VIEWS]; u32 n_views;   /* producer adds; `view` is the recorder's */
    u32 rtex[RSX_BE_MAX_TEXTURES], rreal[RSX_BE_MAX_TEXTURES], rmask; rsx_be_sampler_desc rsamp[RSX_BE_MAX_TEXTURES];   /* recorder: textures of the last draw */
    unsigned drains[12], waits; u64 wait_ticks; unsigned frames;
} s_nxr = { .mu = PTHREAD_MUTEX_INITIALIZER, .work = PTHREAD_COND_INITIALIZER, .idle = PTHREAD_COND_INITIALIZER };
static const char* const s_nxr_names[12] = { "submit", "tex-create", "tex-upload", "color-create", "view", "depth-create", "snapshot", "pipeline", "readback", "chunk", "big-draw", "other" };

/* ---- recorder ---- */
static void nxr_serials(void)
{
    u64 done = 0;
    s_nxr.be->commit_serial(s_nxr.be->user, &done);
    u32 k = 0;
    while (k < s_nxr.ser_n && s_nxr.ser[k].serial <= done) k++;
    if (!k) return;
    __atomic_store_n(&s_nxr.gpu_done, s_nxr.ser[k - 1].draw, __ATOMIC_RELEASE);
    s_nxr.ser_n -= k;
    memmove(s_nxr.ser, s_nxr.ser + k, s_nxr.ser_n * sizeof s_nxr.ser[0]);
}
static void nxr_drawn(u64 draw)
{
    const u64 serial = s_nxr.be->commit_serial(s_nxr.be->user, NULL);
    if (s_nxr.ser_n && (s_nxr.ser[s_nxr.ser_n - 1].serial == serial || s_nxr.ser_n == 63)) {
        s_nxr.ser[s_nxr.ser_n - 1].serial = serial; s_nxr.ser[s_nxr.ser_n - 1].draw = draw;
        return;
    }
    s_nxr.ser[s_nxr.ser_n].serial = serial; s_nxr.ser[s_nxr.ser_n++].draw = draw;
    nxr_serials();
}
static u32 nxr_real(u32 t)
{
    if (!(t & NXR_VIEW)) return t;
    const u32 i = t & ~NXR_VIEW, surface = s_nxr.views[i].surface, v = s_nxr.views[i].view;
    if (v && s_eobj[v].kind == VK_ENG_VIEW && s_eobj[v].surface == surface && s_eobj[v].remap == s_nxr.views[i].remap && s_eobj[v].rsx_fmt == s_nxr.views[i].fmt) return v;
    return s_nxr.views[i].view = s_nxr.be->surface_view(s_nxr.be->user, surface, s_nxr.views[i].remap, s_nxr.views[i].fmt);
}
static void nxr_do_draw(const nxr_packet* p, u64 draw)
{
    const rsx_draw_backend* be = s_nxr.be; void* u = be->user;
    const u8* at = (const u8*)p + NXR_UP(sizeof *p);
    const u32 n = p->bound & 1u ? (u32)__builtin_popcount(p->tex_mask) : 0u;
    const u32* th = (const u32*)at; const rsx_be_sampler_desc* sd = (const rsx_be_sampler_desc*)(at + n * 4u);
    u32 i = 0;
    for (u32 m = n ? p->tex_mask : 0u; m; m &= m - 1u, i++) { const u32 k = (u32)__builtin_ctz(m); s_nxr.rtex[k] = th[i]; s_nxr.rsamp[k] = sd[i]; }
    at += NXR_UP(n * (4u + sizeof *sd));
    for (u32 m = p->vs_mask; m; m &= m - 1u, at += NXR_VS_BLOCK) {
        const u32 b = (u32)__builtin_ctz(m) * NXR_VS_BLOCK, all = RSX_DSP_NUM_CONSTANTS * 16u;
        memcpy(s_nxr.vsc + b, at, all - b < NXR_VS_BLOCK ? all - b : NXR_VS_BLOCK);
    }
    if (p->bound & 2u) { memcpy(s_nxr.vsc + RSX_DSP_NUM_CONSTANTS * 16u, at, 48); at += 48; }
    be->bind_targets(u, p->rt, p->n_rt, p->depth);
    be->bind_pipeline(u, p->pipeline);
    if (p->bound & 2u) be->bind_vs_constants(u, s_nxr.vsc, p->vs_bytes);
    if (p->bound & 4u) {
        const u32 ps = p->ps_bytes < sizeof s_nxr.psc ? p->ps_bytes : (u32)sizeof s_nxr.psc;
        memcpy(s_nxr.psc, at, ps); be->bind_ps_constants(u, s_nxr.psc, ps); at += NXR_UP(p->ps_bytes);
    }
    u32 rebind = p->bound & 1u;
    if (rebind) s_nxr.rmask = p->tex_mask;
    for (u32 m = s_nxr.rmask; m; m &= m - 1u) {
        const u32 k = (u32)__builtin_ctz(m), v = nxr_real(s_nxr.rtex[k]);
        if (v != s_nxr.rreal[k]) { s_nxr.rreal[k] = v; rebind = 1; }
    }
    if (rebind) be->bind_textures(u, s_nxr.rreal, s_nxr.rsamp, s_nxr.rmask);
    be->bind_vertex_textures(u, NULL, NULL, p->vtex_mask);
    be->set_viewport(u, p->vp[0], p->vp[1], p->vp[2], p->vp[3]);
    be->set_scissor(u, p->sc[0], p->sc[1], p->sc[2], p->sc[3]);
    be->set_stencil_ref(u, p->stencil);
    be->set_depth_bounds(u, p->bounds[0], p->bounds[1]);
    be->set_blend_color(u, p->blend);
    be->set_depth_bias(u, p->slope, p->units, p->depth_bits);
    be->set_opaque_units(u, p->opaque);
    if (p->inline_draw) {
        const u32 vb = NXR_UP(p->n_verts * p->stride);
        be->draw(u, (rsx_topology)p->topology, at, p->n_verts, p->stride, p->n_index ? (const u32*)(at + vb) : NULL, p->n_index);
    } else be->draw_cached(u, (rsx_topology)p->topology, p->chunk, p->vb_off, p->n_verts, p->stride, p->ib_off, p->n_index);
    nxr_drawn(draw);
}
static void* nxr_main(void* arg)
{
    (void)arg;
    extern void nx_thread_register(const char*);
    nx_thread_register("video record");
    const rsx_draw_backend* be = s_nxr.be; void* u = be->user;
    u64 at = 0, draw = 0;
    for (;;) {
        u64 head = __atomic_load_n(&s_nxr.head, __ATOMIC_ACQUIRE);
        if (at == head) {
            pthread_mutex_lock(&s_nxr.mu);
            __atomic_store_n(&s_nxr.asleep, 1, __ATOMIC_SEQ_CST);
            while ((head = __atomic_load_n(&s_nxr.head, __ATOMIC_SEQ_CST)) == at) pthread_cond_wait(&s_nxr.work, &s_nxr.mu);
            __atomic_store_n(&s_nxr.asleep, 0, __ATOMIC_SEQ_CST);
            pthread_mutex_unlock(&s_nxr.mu);
        }
        const nxr_packet* p = (const nxr_packet*)(s_nxr.ring + at % NXR_BYTES);
        /* The packets before this one are free: what later draws use again was copied out. */
        __atomic_store_n(&s_nxr.tail, at, __ATOMIC_RELEASE);
        switch (p->op) {
        case NXR_DRAW: nxr_do_draw(p, ++draw); break;
        case NXR_CLEAR_COLOR:
            if (p->has_rect) be->clear_color_rect(u, p->a, p->f, p->rect[0], p->rect[1], p->rect[2], p->rect[3]);
            else be->clear_color(u, p->a, p->f);
            break;
        case NXR_CLEAR_DEPTH:
            if (p->has_rect) be->clear_depth_stencil_rect(u, p->a, p->b, p->f[0], (u8)p->c, p->rect[0], p->rect[1], p->rect[2], p->rect[3]);
            else be->clear_depth_stencil(u, p->a, p->b, p->f[0], (u8)p->c);
            break;
        case NXR_PRESENT: be->present(u, p->a); nxr_serials(); __atomic_fetch_add(&s_nxr.presented, 1, __ATOMIC_SEQ_CST); break;
        case NXR_TEXTURE_RELEASE: be->texture_release(u, p->a); break;
        case NXR_COLOR_RELEASE: be->color_target_release(u, p->a); break;
        case NXR_DEPTH_RELEASE: be->depth_target_release(u, p->a); break;
        default: break;
        }
        at += p->bytes;
        __atomic_store_n(&s_nxr.done, at, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&s_nxr.waiting, __ATOMIC_SEQ_CST)) {
            pthread_mutex_lock(&s_nxr.mu); pthread_cond_signal(&s_nxr.idle); pthread_mutex_unlock(&s_nxr.mu);
        }
    }
    return NULL;
}

/* ---- producer: the video thread ---- */
static void nxr_call(void)
{
    s_nxr.unsent = 0;
    if (!__atomic_load_n(&s_nxr.asleep, __ATOMIC_SEQ_CST)) return;
    pthread_mutex_lock(&s_nxr.mu); pthread_cond_signal(&s_nxr.work); pthread_mutex_unlock(&s_nxr.mu);
}
/* until `*what` has come to `to` */
static void nxr_wait(const u64* what, u64 to)
{
    if (__atomic_load_n(what, __ATOMIC_ACQUIRE) >= to) return;
    const u64 t0 = nxr_tick();
    nxr_call();
    pthread_mutex_lock(&s_nxr.mu);
    __atomic_store_n(&s_nxr.waiting, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(what, __ATOMIC_SEQ_CST) < to) pthread_cond_wait(&s_nxr.idle, &s_nxr.mu);
    __atomic_store_n(&s_nxr.waiting, 0, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&s_nxr.mu);
    s_nxr.waits++; s_nxr.wait_ticks += nxr_tick() - t0;
}
static void nxr_drain(u32 why) { if (__atomic_load_n(&s_nxr.done, __ATOMIC_ACQUIRE) != s_nxr.head) { s_nxr.drains[why]++; nxr_wait(&s_nxr.done, s_nxr.head); } }
static nxr_packet* nxr_room(u32 bytes)
{
    const u32 left = NXR_BYTES - (u32)(s_nxr.head % NXR_BYTES);
    if (left < bytes) {
        /* tail trails the packet being carried out, which starts at or after it. */
        if (s_nxr.head + left > NXR_BYTES) nxr_wait(&s_nxr.tail, s_nxr.head + left - NXR_BYTES);
        nxr_packet* w = (nxr_packet*)(s_nxr.ring + s_nxr.head % NXR_BYTES);
        w->bytes = left; w->op = NXR_WRAP;
        __atomic_store_n(&s_nxr.head, s_nxr.head + left, __ATOMIC_SEQ_CST);
    }
    if (s_nxr.head + bytes > NXR_BYTES) nxr_wait(&s_nxr.tail, s_nxr.head + bytes - NXR_BYTES);
    return (nxr_packet*)(s_nxr.ring + s_nxr.head % NXR_BYTES);
}
static void nxr_send(nxr_packet* p, u32 bytes, int now)
{
    p->bytes = bytes;
    __atomic_store_n(&s_nxr.head, s_nxr.head + bytes, __ATOMIC_SEQ_CST);
    if (now || ++s_nxr.unsent >= NXR_WAKE) nxr_call();
}
static void nxr_small(u32 op, u32 a, u32 b, u32 c, const float* f, u32 nf, const u32* rect, int now)
{
    const u32 bytes = NXR_UP(sizeof(nxr_packet));
    nxr_packet* p = nxr_room(bytes);
    p->op = op; p->a = a; p->b = b; p->c = c; p->has_rect = rect != NULL;
    if (nf) memcpy(p->f, f, nf * 4u);
    if (rect) memcpy(p->rect, rect, 16);
    nxr_send(p, bytes, now);
}
static void nxr_bind_targets(void* u, const u32* s, u32 n, u32 depth) { (void)u; s_nxr.st.n_rt = n; for (u32 i = 0; i < n && i < RSX_BE_MAX_COLOR_TARGETS; i++) s_nxr.st.rt[i] = s[i]; s_nxr.st.depth = depth; }
static void nxr_bind_pipeline(void* u, u32 p) { (void)u; s_nxr.st.pipeline = p; }
static void nxr_bind_vs(void* u, const void* d, u32 n) { (void)u; s_nxr.vs = d; s_nxr.st.vs_bytes = n; s_nxr.st.bound |= 2u; }
static void nxr_bind_ps(void* u, const void* d, u32 n) { (void)u; s_nxr.ps = d; s_nxr.st.ps_bytes = n; s_nxr.st.bound |= 4u; }
static void nxr_bind_tex(void* u, const u32* t, const rsx_be_sampler_desc* s, u32 m) 
{
    (void)u;
    for (u32 k = m; k; k &= k - 1u) { const u32 i = (u32)__builtin_ctz(k); s_nxr.tex[i] = t[i]; s_nxr.samp[i] = s[i]; }
    s_nxr.st.tex_mask = m; s_nxr.st.bound |= 1u;
}
static void nxr_bind_vtex(void* u, const u32* t, const rsx_be_sampler_desc* s, u32 m) { (void)u; (void)t; (void)s; s_nxr.st.vtex_mask = m; }
static void nxr_viewport(void* u, float x, float y, float w, float h) { (void)u; s_nxr.st.vp[0] = x; s_nxr.st.vp[1] = y; s_nxr.st.vp[2] = w; s_nxr.st.vp[3] = h; }
static void nxr_scissor(void* u, u32 x, u32 y, u32 w, u32 h) { (void)u; s_nxr.st.sc[0] = x; s_nxr.st.sc[1] = y; s_nxr.st.sc[2] = w; s_nxr.st.sc[3] = h; }
static void nxr_stencil(void* u, u32 r) { (void)u; s_nxr.st.stencil = r; }
static void nxr_bounds(void* u, float a, float b) { (void)u; s_nxr.st.bounds[0] = a; s_nxr.st.bounds[1] = b; }
static void nxr_blend(void* u, const float c[4]) { (void)u; memcpy(s_nxr.st.blend, c, 16); }
static void nxr_bias(void* u, float s, float n, u32 b) { (void)u; s_nxr.st.slope = s; s_nxr.st.units = n; s_nxr.st.depth_bits = b; }
static void nxr_opaque(void* u, u32 m) { (void)u; s_nxr.st.opaque = m; }

static void nxr_emit(u32 vb, u32 ib, const void* verts, const void* indices)
{
    const u32 bound = s_nxr.st.bound, n = bound & 1u ? (u32)__builtin_popcount(s_nxr.st.tex_mask) : 0u;
    const u32 vs = bound & 2u ? nx_const_blocks & ((1u << NXR_VS_BLOCKS) - 1u) : 0u;
    const u32 ps = bound & 4u ? s_nxr.st.ps_bytes : 0u;
    const u32 bytes = NXR_UP(sizeof(nxr_packet)) + NXR_UP(n * (4u + (u32)sizeof(rsx_be_sampler_desc)))
                    + (u32)__builtin_popcount(vs) * NXR_VS_BLOCK + (bound & 2u ? 48u : 0u) + NXR_UP(ps) + NXR_UP(vb) + NXR_UP(ib);
    nxr_packet* p = nxr_room(bytes);
    *p = s_nxr.st; p->op = NXR_DRAW; p->vs_mask = vs;
    u8* at = (u8*)p + NXR_UP(sizeof *p);
    u32* th = (u32*)at; rsx_be_sampler_desc* sd = (rsx_be_sampler_desc*)(at + n * 4u);
    for (u32 m = n ? s_nxr.st.tex_mask : 0u; m; m &= m - 1u) { const u32 k = (u32)__builtin_ctz(m); *th++ = s_nxr.tex[k]; *sd++ = s_nxr.samp[k]; }
    at += NXR_UP(n * (4u + sizeof *sd));
    const u8* from = (const u8*)s_nxr.vs;
    for (u32 m = vs; m; m &= m - 1u, at += NXR_VS_BLOCK) {
        const u32 b = (u32)__builtin_ctz(m) * NXR_VS_BLOCK, all = RSX_DSP_NUM_CONSTANTS * 16u;
        memcpy(at, from + b, all - b < NXR_VS_BLOCK ? all - b : NXR_VS_BLOCK);
    }
    if (bound & 2u) { nx_const_blocks = 0; memcpy(at, from + RSX_DSP_NUM_CONSTANTS * 16u, 48); at += 48; }
    if (ps) { memcpy(at, s_nxr.ps, ps); at += NXR_UP(ps); }
    s_nxr.st.bound = 0;
    if (vb) { memcpy(at, verts, vb); at += NXR_UP(vb); }
    if (ib) memcpy(at, indices, ib);
    s_nxr.draws++;
    nxr_send(p, bytes, 0);
}
static void nxr_draw(void* u, rsx_topology t, const void* v, u32 n, u32 stride, const u32* idx, u32 ni)
{
    (void)u;
    nxr_packet* s = &s_nxr.st;
    s->topology = (u32)t; s->n_verts = n; s->stride = stride; s->n_index = idx ? ni : 0; s->inline_draw = 1;
    const u64 vb = (u64)n * stride, ib = idx ? (u64)ni * 4u : 0;
    if (vb + ib > NXR_BYTES / 4u) { VK_LOG("record thread: a draw of %llu bytes left out\n", (unsigned long long)(vb + ib)); return; }
    nxr_emit((u32)vb, (u32)ib, v, idx);
}
static void nxr_draw_cached(void* u, rsx_topology t, u32 chunk, u32 vb, u32 n, u32 stride, u32 ib, u32 ni)
{
    (void)u;
    nxr_packet* s = &s_nxr.st;
    s->topology = (u32)t; s->chunk = chunk; s->vb_off = vb; s->n_verts = n; s->stride = stride; s->ib_off = ib; s->n_index = ni; s->inline_draw = 0;
    nxr_emit(0, 0, NULL, NULL);
}
/* The serial of a draw is its number; it is done when the submission that holds it is. */
static u64 nxr_serial(void* u, u64* done) { (void)u; if (done) *done = __atomic_load_n(&s_nxr.gpu_done, __ATOMIC_ACQUIRE); return s_nxr.draws; }
static void nxr_clear_color(void* u, u32 s, const float c[4]) { (void)u; nxr_small(NXR_CLEAR_COLOR, s, 0, 0, c, 4, NULL, 0); }
static void nxr_clear_color_rect(void* u, u32 s, const float c[4], u32 x, u32 y, u32 w, u32 h) { (void)u; const u32 r[4] = { x, y, w, h }; nxr_small(NXR_CLEAR_COLOR, s, 0, 0, c, 4, r, 0); }
static void nxr_clear_depth(void* u, u32 d, u32 fl, float v, u8 st) { (void)u; nxr_small(NXR_CLEAR_DEPTH, d, fl, st, &v, 1, NULL, 0); }
static void nxr_clear_depth_rect(void* u, u32 d, u32 fl, float v, u8 st, u32 x, u32 y, u32 w, u32 h) { (void)u; const u32 r[4] = { x, y, w, h }; nxr_small(NXR_CLEAR_DEPTH, d, fl, st, &v, 1, r, 0); }
static void nxr_present(void* u, u32 s)
{
    (void)u;
    nxr_wait(&s_nxr.presented, s_nxr.presents);         /* the frame before this one is out */
    s_nxr.presents++;
    nxr_small(NXR_PRESENT, s, 0, 0, NULL, 0, NULL, 1);
    if (++s_nxr.frames == 300) {
        char text[256]; int n = 0;
        for (u32 i = 0; i < 12; i++) if (s_nxr.drains[i]) n += snprintf(text + n, sizeof text - (size_t)n, " %s=%.1f", s_nxr_names[i], s_nxr.drains[i] / 300.0);
        text[n] = 0;
        VK_LOG("record thread: waits per frame %.2f, %.2f ms; for:%s\n", s_nxr.waits / 300.0, (double)s_nxr.wait_ticks / 19200.0 / 300.0, text);
        memset(s_nxr.drains, 0, sizeof s_nxr.drains); s_nxr.waits = 0; s_nxr.wait_ticks = 0; s_nxr.frames = 0;
    }
}
static void nxr_tex_release(void* u, u32 t) { (void)u; nxr_small(NXR_TEXTURE_RELEASE, t, 0, 0, NULL, 0, NULL, 0); }
static void nxr_color_release(void* u, u32 t) { (void)u; nxr_small(NXR_COLOR_RELEASE, t, 0, 0, NULL, 0, NULL, 0); }
static void nxr_depth_release(void* u, u32 t) { (void)u; nxr_small(NXR_DEPTH_RELEASE, t, 0, 0, NULL, 0, NULL, 0); }
static u32 nxr_view(void* u, u32 s, u32 remap, u32 fmt)
{
    (void)u;
    if (!s) return 0;
    for (u32 i = 0; i < s_nxr.n_views; i++) if (s_nxr.views[i].surface == s && s_nxr.views[i].remap == remap && s_nxr.views[i].fmt == fmt) return NXR_VIEW | i;
    if (s_nxr.n_views == NXR_VIEWS) { nxr_drain(4); return s_nxr.be->surface_view(u, s, remap, fmt); }     /* names are never used again for another view: the engine may keep them */
    const u32 i = s_nxr.n_views++;
    s_nxr.views[i].surface = s; s_nxr.views[i].remap = remap; s_nxr.views[i].fmt = fmt; s_nxr.views[i].view = 0;
    return NXR_VIEW | i;
}
#define B s_nxr.be
static void nxr_submit(void* u, u32 why) { nxr_drain(0); B->submit_and_wait(u, why); }
static int nxr_init(void* u, u32 w, u32 h) { nxr_drain(11); return B->init(u, w, h); }
static void nxr_shutdown(void* u) { nxr_drain(11); B->shutdown(u); }
static int nxr_tile(void* u, u32 i, const CellGcmTileInfo* a, const CellGcmTileInfo* b, u32 at, u32 n) { nxr_drain(11); return B->tile_transition(u, i, a, b, at, n); }
static u32 nxr_tex_create(void* u, rsx_be_format f, u32 w, u32 h, u32 m, u32 c, u32 r, u32 x) { nxr_drain(1); return B->texture_create(u, f, w, h, m, c, r, x); }
static void nxr_tex_upload(void* u, u32 t, u32 f, u32 m, u32 w, u32 h, const void* s, u32 rb, u32 r) { nxr_drain(2); B->texture_upload(u, t, f, m, w, h, s, rb, r); }
static u32 nxr_color_create(void* u, rsx_be_format f, u32 w, u32 h, const void* s, u32 rb) { nxr_drain(3); return B->color_target_create(u, f, w, h, s, rb); }
static void nxr_color_write(void* u, u32 s, u32 x, u32 y, u32 w, u32 h, const void* r, u32 rb) { nxr_drain(8); B->color_target_write(u, s, x, y, w, h, r, rb); }
static int nxr_depth_write(void* u, u32 d, u32 x, u32 y, u32 w, u32 h, const float* r, u32 rb) { nxr_drain(8); return B->depth_target_write(u, d, x, y, w, h, r, rb); }
static u32 nxr_depth_create(void* u, u32 w, u32 h) { nxr_drain(5); return B->depth_target_create(u, w, h); }
static u32 nxr_depth_snap(void* u, u32 d, u32 w, u32 h) { nxr_drain(6); return B->depth_snapshot(u, d, w, h); }
static u32 nxr_color_snap(void* u, u32 s) { nxr_drain(6); return B->color_snapshot(u, s); }
static u32 nxr_pipe_create(void* u, const char* a, const char* b, const rsx_be_render_state* r, const rsx_vertex_layout_plan* l, u32 s, rsx_be_format f, u32 n) { nxr_drain(7); return B->pipeline_create(u, a, b, r, l, s, f, n); }
static void nxr_pipe_release(void* u, u32 p) { nxr_drain(7); B->pipeline_release(u, p); }
static void nxr_pipe_program(void* u, u32 p, const u8* c, u32 n) { nxr_drain(7); B->pipeline_position_program(u, p, c, n); }
static void nxr_readback(void* u, u32 s, u32 x, u32 y, u32 w, u32 h, void* o, u32 p) { nxr_drain(8); B->readback(u, s, x, y, w, h, o, p); }
static int nxr_depth_readback(void* u, u32 s, u32 x, u32 y, u32 w, u32 h, float* o, u32 p) { nxr_drain(8); return B->depth_readback(u, s, x, y, w, h, o, p); }
static u32 nxr_chunk_create(void* u, u32 n, u8** c) { nxr_drain(9); return B->vcache_chunk_create(u, n, c); }
static void nxr_chunk_release(void* u, u32 c) { nxr_drain(9); B->vcache_chunk_release(u, c); }
#undef B

static const rsx_draw_backend* nxr_backend(const rsx_draw_backend* be)
{
    const char* e = getenv("NX_RECORD_THREAD");
    if (!(e ? atoi(e) : NX_RECORD_THREAD_DEFAULT)) return be;
    /* Every function of the table is either below or empty in the backend. */
    if (be->texture_create_3d || be->texture_upload_3d || be->depth_as_color || be->depth_snapshot_into || be->vcache_chunk_invalidate ||
        !be->draw_cached || !be->set_opaque_units || !be->set_depth_bias || !be->set_blend_color || !be->set_depth_bounds) { VK_LOG("record thread: the backend's table has changed; off\n"); return be; }
    s_nxr.be = be; s_nxr.ring = (u8*)aligned_alloc(64, NXR_BYTES); nx_const_blocks = ~0u;
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, 1u << 20);
    if (!s_nxr.ring || pthread_create(&t, &a, nxr_main, NULL)) { VK_LOG("record thread: not started\n"); return be; }
    rsx_draw_backend* p = &s_nxr.proxy; *p = *be;
#define NXR_SET(field, fn) do { if (be->field) p->field = fn; } while (0)
    NXR_SET(init, nxr_init); NXR_SET(shutdown, nxr_shutdown); NXR_SET(submit_and_wait, nxr_submit); NXR_SET(tile_transition, nxr_tile);
    NXR_SET(texture_create, nxr_tex_create); NXR_SET(texture_upload, nxr_tex_upload); NXR_SET(texture_release, nxr_tex_release);
    NXR_SET(color_target_create, nxr_color_create); NXR_SET(color_target_release, nxr_color_release); NXR_SET(color_target_write, nxr_color_write);
    NXR_SET(depth_target_write, nxr_depth_write); NXR_SET(surface_view, nxr_view); NXR_SET(depth_target_create, nxr_depth_create); NXR_SET(depth_target_release, nxr_depth_release);
    NXR_SET(depth_snapshot, nxr_depth_snap); NXR_SET(color_snapshot, nxr_color_snap); NXR_SET(pipeline_create, nxr_pipe_create); NXR_SET(pipeline_release, nxr_pipe_release);
    NXR_SET(pipeline_position_program, nxr_pipe_program); NXR_SET(bind_targets, nxr_bind_targets); NXR_SET(bind_pipeline, nxr_bind_pipeline);
    NXR_SET(bind_vs_constants, nxr_bind_vs); NXR_SET(bind_ps_constants, nxr_bind_ps); NXR_SET(bind_textures, nxr_bind_tex); NXR_SET(bind_vertex_textures, nxr_bind_vtex);
    NXR_SET(set_viewport, nxr_viewport); NXR_SET(set_scissor, nxr_scissor); NXR_SET(set_stencil_ref, nxr_stencil); NXR_SET(set_depth_bounds, nxr_bounds);
    NXR_SET(set_blend_color, nxr_blend); NXR_SET(set_depth_bias, nxr_bias); NXR_SET(set_opaque_units, nxr_opaque);
    NXR_SET(draw, nxr_draw); NXR_SET(draw_cached, nxr_draw_cached); NXR_SET(commit_serial, nxr_serial);
    NXR_SET(clear_color, nxr_clear_color); NXR_SET(clear_color_rect, nxr_clear_color_rect); NXR_SET(clear_depth_stencil, nxr_clear_depth); NXR_SET(clear_depth_stencil_rect, nxr_clear_depth_rect);
    NXR_SET(present, nxr_present); NXR_SET(readback, nxr_readback); NXR_SET(depth_readback, nxr_depth_readback);
    NXR_SET(vcache_chunk_create, nxr_chunk_create); NXR_SET(vcache_chunk_release, nxr_chunk_release);
#undef NXR_SET
    VK_LOG("record thread: on\n");
    return p;
}
