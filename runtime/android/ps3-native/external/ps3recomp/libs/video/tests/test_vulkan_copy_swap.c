/* Vulkan engine: a full copy between two equal targets swaps their images instead.
 * The same random frames are drawn with the swap on and off; every target has to hold
 * the same picture, also when the height changes while a copy is still owed.
 * Synthetic: no guest memory, no game data. Run it under the validation layer. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#ifndef PS3RECOMP_AUTO_GRAPHICS
#define PS3RECOMP_AUTO_GRAPHICS 1
#endif
/* The guest's vertex program is stood in for by its result: position = attribute 0,
 * coordinate 0 = attribute 1, colour 0 = 1. Its interpreter has tests of its own. */
#define rsx_vp_eval_position test_eval_position
#define rsx_vp_eval_outputs  test_eval_outputs
#include "../rsx_vulkan_backend.c"
#include <assert.h>
int test_eval_position(const u8* uc, u32 n, const float v[16][4], const float* c, float out[4])
{ (void)uc; (void)n; (void)c; memcpy(out, v[0], 16); return 1; }
int test_eval_outputs(const u8* uc, u32 n, const float v[16][4], const float* c, float out[16][4])
{
    (void)uc; (void)n; (void)c;
    memset(out, 0, 16 * 16);
    memcpy(out[0], v[0], 16); memcpy(out[7], v[1], 16);
    for (int i = 0; i < 4; i++) out[1][i] = 1.0f;
    return 1;
}

u8* vm_base; u32 ppu_vm_size;
u32 cellGcmResolveLocated(int local, u32 offset) { (void)local; (void)offset; assert(!"no guest memory"); return 0; }
u32 cellGcmResolveIO(u32 offset) { (void)offset; assert(!"no guest IO"); return 0; }
void cellGcm_replay_display_buffers_to_engine(void) {}
static rsx_backend* s_fixture_backend;
void rsx_set_backend(rsx_backend* backend) { s_fixture_backend = backend; }
rsx_backend* rsx_get_backend(void) { return s_fixture_backend; }

static int failures, checks;
#define CHECK(v, name) do { checks++; if (!(v)) { failures++; printf("FAIL %s\n", name); } } while (0)

/* The automatic graphics, driven by hand. */
static int s_test_height = 720, s_test_presents;
int  auto_gfx_height(void) { return s_test_height; }
int  auto_gfx_wants_gpu_time(void) { return 0; }
int  auto_gfx_finished(void) { return 0; }
void auto_gfx_gpu_time(double ms) { (void)ms; }
void auto_gfx_compiled(double ms) { (void)ms; }
void auto_gfx_presented(double now, unsigned step) { (void)now; (void)step; s_test_presents++; }


static const char* VS =
    "struct VSIn { float4 a0 : ATTR0; float4 a1 : ATTR1; };\n"
    "struct PSInput { float4 pos : SV_Position; float4 col0 : COLOR0; float4 tc0 : TEXCOORD0; };\n"
    "PSInput main(VSIn i) { PSInput o; o.pos = i.a0; o.col0 = (float4)1; o.tc0 = i.a1; return o; }\n";
static const char* VS_COLOUR =
    "struct VSIn { float4 a0 : ATTR0; float4 a1 : ATTR1; };\n"
    "struct PSInput { float4 pos : SV_Position; float4 col0 : COLOR0; float4 tc0 : TEXCOORD0; };\n"
    "PSInput main(VSIn i) { PSInput o; o.pos = i.a0; o.col0 = i.a1; o.tc0 = (float4)0; return o; }\n";
#define PS_HEAD \
    "Texture2D rsx_tex[16] : register(t0);\nSamplerState rsx_samp[16] : register(s0);\n" \
    "struct PSInput { float4 pos : SV_Position; float4 col0 : COLOR0; float4 tc0 : TEXCOORD0; };\n"
static const char* PS_COLOUR = PS_HEAD "float4 main(PSInput i) : SV_TARGET { return i.col0; }\n";
static const char* PS_COPY = PS_HEAD         /* what rsx_fp_decompiler.c writes for "texel times colour" */
    "float4 main(PSInput input) : SV_TARGET {\n"
    "    float4 r_0 = (float4)0;\n"
    "    { float4 _v = (float4)(rsx_tex[0].Sample(rsx_samp[0], ((input.tc0).xyzw).xy)); r_0.xyzw = _v.xyzw; }\n"
    "    { float4 _v = (float4)(((r_0).xyzw) * ((saturate(input.col0)).xyzw)); r_0.xyzw = _v.xyzw; }\n"
    "    float4 _o = (float4)r_0;\n"
    "    return (_o == _o) ? _o : (float4)0;\n"
    "}\n";

enum { H = 720, N = 4, FRAMES = 60, CHECKS = FRAMES * N };
static int W[N];
static u32 rt[N], zt, flat, deep, copy;
static u8 *pic[2][CHECKS], px[2560 * H * 4];
static u64 rng;
static u32 rnd(u32 n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (u32)(rng >> 20) % n; }

static void bind(int t, u32 z)
{
    vk_eng_bind_targets(NULL, &rt[t], 1, z);
    vk_eng_set_viewport(NULL, 0, 0, (float)W[t], H);
    vk_eng_set_scissor(NULL, 0, 0, (u32)W[t], H);
}
static void quad(u32 pipe, float x0, float y0, float x1, float y1, float z, const float* colour)
{
    const float c[6][2] = { {x0,y0},{x1,y0},{x0,y1},{x1,y0},{x1,y1},{x0,y1} };
    float v[6 * 8];
    for (int i = 0; i < 6; i++) {
        const float x = c[i][0], y = c[i][1], tc[4] = { (x + 1) / 2, (1 - y) / 2, 0, 1 };
        v[i * 8] = x; v[i * 8 + 1] = y; v[i * 8 + 2] = z; v[i * 8 + 3] = 1.0f;
        memcpy(v + i * 8 + 4, colour ? colour : tc, 16);
    }
    vk_eng_bind_pipeline(NULL, pipe);
    vk_eng_draw(NULL, RSX_TOPOLOGY_TRIANGLES, v, 6, 32, NULL, 0);
}
static void copies(int from, int to)
{
    rsx_be_sampler_desc sd[16]; memset(sd, 0, sizeof sd);
    sd[0].min_linear = sd[0].mag_linear = 1; sd[0].wrap_s = sd[0].wrap_t = 3; sd[0].max_aniso = 1;
    u32 tx[16] = { vk_eng_surface_view(NULL, rt[from], 0xAAE4, 0x85) };      /* asked for at every use, as the engine does */
    bind(to, 0);
    vk_eng_bind_textures(NULL, tx, sd, 1);
    quad(copy, -1, -1, 1, 1, 0.5f, NULL);
    vk_eng_bind_textures(NULL, tx, sd, 0);
}
static void paints(int t, int with_depth)
{
    bind(t, with_depth ? zt : 0);
    for (u32 n = 1 + rnd(3); n; n--) {
        const float x = (float)rnd(16) / 8 - 1, y = (float)rnd(16) / 8 - 1, c[4] = { (float)rnd(5) / 4, (float)rnd(5) / 4, (float)rnd(5) / 4, 1 };
        quad(with_depth ? deep : flat, x, y, x + 0.25f + (float)rnd(8) / 8, y + 0.25f + (float)rnd(8) / 8, (float)(1 + rnd(7)) / 8, c);
    }
}

static void run(int swaps, int resize)
{
    static const int heights[] = { 720, 660, 600, 720, 480, 1080, 720 };
    s_swap_switch = swaps; rng = 88172645463325252ull;
    s_test_height = 720; vk_eng_present(NULL, rt[0]);
    for (int i = 0; i < N; i++) {
        const float c[4] = { (float)i / N, 0.5f, 1.0f - (float)i / N, 1 };
        vk_eng_clear_color(NULL, rt[i], c);
    }
    for (int f = 0; f < FRAMES; f++) {
        /* A copy that had to be made after all stops further swaps for a while: not here, half the time. */
        if (f % 4 < 2) for (int i = 0; i < N; i++) s_eobj[rt[i]].swap_hold = 0;
        for (u32 n = 3 + rnd(6); n; n--) {
            const int a = (int)rnd(N), b = (a + 1 + (int)rnd(N - 1)) % N;
            const float grey[4] = { 0.25f, 0.25f, 0.25f, 1 };
            switch (rnd(8)) {
            case 0: vk_eng_clear_color(NULL, rt[a], grey); break;
            case 1: paints(a, a < 2); break;
            case 2: vk_eng_clear_depth_stencil(NULL, zt, RSX_BE_CLEAR_DEPTH, 1.0f, 0); paints(0, 1); break;
            case 3: copies(a, b); copies(b, (b + 1) % N == a ? (b + 2) % N : (b + 1) % N); break;     /* a chain */
            default: copies(a, b);
            }
        }
        if (rnd(2)) copies(0, 1);                       /* often still owed at the present */
        if (resize) s_test_height = heights[(f / 5) % 7];
        vk_eng_present(NULL, rt[1]);
        if (f % 3) continue;                            /* reading settles what is owed */
        for (int i = 0; i < N; i++) {
            vk_eng_readback(NULL, rt[i], 0, 0, (u32)W[i], H, px, (u32)W[i] * 4);
            u8** p = &pic[!swaps][f * N + i];
            if (!*p) *p = malloc((size_t)W[i] * H * 4);
            memcpy(*p, px, (size_t)W[i] * H * 4);
        }
    }
}

int main(void)
{
    setenv("PS3RECOMP_RSX_ENGINE", "dispatch", 1);
    setenv("PS3RECOMP_VK_GUEST_PROGRAMS", "1", 1);
    setenv("PS3RECOMP_GRAPHICS_CONFIG", "", 1);
    if (!getenv("PS3RECOMP_VK_WINDOW")) setenv("PS3RECOMP_VK_WINDOW", "0", 1);
    if (rsx_vulkan_backend_init(1280, H, "copy swap synthetic") != 0) { printf("SKIP: no Vulkan device\n"); return 0; }
    CHECK(s_vk.eng_active && s_g.on, "engine and guest programs");
    if (!s_vk.eng_active || !s_g.on) return 1;
    if (vk_ms_on()) { printf("SKIP: copies are not swapped with MSAA\n"); return 0; }

    for (int i = 0; i < N; i++) {
        W[i] = 1280;
        rsx_vk_set_next_rt_display(i == N - 1);
        rt[i] = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, (u32)W[i], H, NULL, 0);
    }
    rsx_vk_set_next_rt_display(0);
    zt = vk_eng_depth_target_create(NULL, (u32)W[0], H);
    rsx_be_render_state rs; memset(&rs, 0, sizeof rs);
    rs.color_mask = 0xFFFFFFFFu;
    rsx_vertex_layout_plan lp; memset(&lp, 0, sizeof lp);
    lp.mask = 3; lp.stride = 32; lp.count = 2;
    for (int i = 0; i < 16; i++) lp.slot_by_attr[i] = i < 2 ? i : -1;
    flat = vk_eng_pipeline_create(NULL, VS_COLOUR, PS_COLOUR, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    copy = vk_eng_pipeline_create(NULL, VS, PS_COPY, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    rs.depth_test = 1; rs.depth_write = 1; rs.depth_func = 0x0203;      /* LEQUAL */
    deep = vk_eng_pipeline_create(NULL, VS_COLOUR, PS_COLOUR, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    CHECK(flat && copy && deep && zt, "targets and pipelines");
    static const u8 uc[16];
    vk_eng_pipeline_position_program(NULL, copy, uc, 1);
    static float vs[RSX_MAX_VERTEX_CONSTANTS * 4 + 8];
    for (int i = 0; i < 4; i++) vs[RSX_MAX_VERTEX_CONSTANTS * 4 + i] = 1.0f;
    vk_eng_bind_vs_constants(NULL, vs, sizeof vs);

    for (int resize = 0; resize < 2; resize++) {
        const u64 n0 = s_swap.n_swapped, u0 = s_swap.n_unneeded, m0 = s_swap.n_merged, c0 = s_swap.n_copied;
        run(1, resize);
        const u64 did = s_swap.n_swapped - n0;
        CHECK(did > FRAMES / 2 || !vk_eb_on(), "copies were swapped");
        printf("%s: %llu swaps, %llu never copied, %llu in the next pass, %llu copied\n", resize ? "height changes" : "one height", (unsigned long long)did,
               (unsigned long long)(s_swap.n_unneeded - u0), (unsigned long long)(s_swap.n_merged - m0), (unsigned long long)(s_swap.n_copied - c0));
        const u64 n1 = s_swap.n_swapped;
        run(0, resize);
        CHECK(s_swap.n_swapped == n1, "and none with the switch off");
        for (int i = 0; i < CHECKS; i++) if (pic[0][i]) {
            const size_t bytes = (size_t)W[i % N] * H * 4;
            size_t bad = 0;
            for (size_t k = 0; k < bytes; k++) bad += abs(pic[0][i][k] - pic[1][i][k]) > 1;
            checks++;
            if (bad) { if (failures++ < 12) printf("FAIL frame %d target %d (resize %d): %zu of %zu bytes differ\n", i / N, i % N, resize, bad, bytes); }
        }
    }
    vk_eng_submit_and_wait(NULL, 0);
    rsx_vulkan_backend_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
