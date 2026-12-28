/* Vulkan engine: when the automatic graphics choose another height, every
 * full-size target changes with it and keeps its picture and its depth.
 * Synthetic: no guest memory, no game data. Run it under the validation layer. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#ifndef PS3RECOMP_AUTO_GRAPHICS
#define PS3RECOMP_AUTO_GRAPHICS 1
#endif
#include "../rsx_vulkan_backend.c"
#include <assert.h>
#include <time.h>

u8* vm_base; u32 ppu_vm_size;
u32 cellGcmResolveLocated(int local, u32 offset) { (void)local; (void)offset; assert(!"no guest memory"); return 0; }
u32 cellGcmResolveIO(u32 offset) { (void)offset; assert(!"no guest IO"); return 0; }
void cellGcm_replay_display_buffers_to_engine(void) {}
static rsx_backend* s_fixture_backend;
void rsx_set_backend(rsx_backend* backend) { s_fixture_backend = backend; }
rsx_backend* rsx_get_backend(void) { return s_fixture_backend; }

static int failures, checks;
#define CHECK(v, name) do { checks++; if (!(v)) { failures++; printf("FAIL %s\n", name); } } while (0)

static const char* VS =
    "struct VSIn { float4 a0 : ATTR0; float4 a1 : ATTR1; };\n"
    "struct VSOut { float4 pos : SV_Position; float4 col : TEXCOORD0; };\n"
    "VSOut main(VSIn i) { VSOut o; o.pos = float4(i.a0.xyz, 1.0); o.col = i.a1; return o; }\n";
static const char* PS =
    "struct VSOut { float4 pos : SV_Position; float4 col : TEXCOORD0; };\n"
    "float4 main(VSOut i) : SV_Target0 { return i.col; }\n";
static const char* PS_TEX =
    "Texture2D rsx_tex[16] : register(t0);\nSamplerState rsx_samp[16] : register(s0);\n"
    "struct VSOut { float4 pos : SV_Position; float4 col : TEXCOORD0; };\n"
    "float4 main(VSOut i) : SV_Target0 { return rsx_tex[0].Sample(rsx_samp[0], i.col.xy); }\n";

enum { W = 1280, H = 720 };           /* wide enough to be resized */
static u8 px[W * H * 4];
static const u8* at(u32 x, u32 y) { return px + ((size_t)y * W + x) * 4; }
static void pause_ms(int n) { struct timespec t = { n / 1000, (n % 1000) * 1000000L }; nanosleep(&t, NULL); }

static void tri(u32 pipe, const float (*p)[3], const float (*c)[4], int n)
{
    float v[6 * 8];
    for (int i = 0; i < n; i++) {
        memcpy(v + i * 8, p[i], 12); v[i * 8 + 3] = 1.0f;
        memcpy(v + i * 8 + 4, c[i], 16);
    }
    vk_eng_bind_pipeline(NULL, pipe);
    vk_eng_draw(NULL, RSX_TOPOLOGY_TRIANGLES, v, (u32)n, 32, NULL, 0);
}
static void quad(u32 pipe, float z, float r, float g, float b)
{
    const float p[6][3] = { {-1,-1,z},{1,-1,z},{-1,1,z},{1,-1,z},{1,1,z},{-1,1,z} };
    float c[6][4];
    for (int i = 0; i < 6; i++) { c[i][0] = r; c[i][1] = g; c[i][2] = b; c[i][3] = 1.0f; }
    tri(pipe, p, (const float (*)[4])c, 6);
}
static void target(u32 rt, u32 z)
{
    vk_eng_bind_targets(NULL, &rt, 1, z);
    vk_eng_set_viewport(NULL, 0, 0, W, H);
    vk_eng_set_scissor(NULL, 0, 0, W, H);
}
static u32 mean(u32 x0, u32 y0, u32 x1, u32 y1, int c)
{
    u64 s = 0;
    for (u32 y = y0; y < y1; y++) for (u32 x = x0; x < x1; x++) s += at(x, y)[c];
    return (u32)(s / ((u64)(x1 - x0) * (y1 - y0)));
}

/* The automatic graphics, driven by hand. */
static int s_test_height = 720, s_test_presents;
int  auto_gfx_height(void) { return s_test_height; }
int  auto_gfx_wants_gpu_time(void) { return 0; }
int  auto_gfx_finished(void) { return 0; }
void auto_gfx_gpu_time(double ms) { (void)ms; }
void auto_gfx_compiled(double ms) { (void)ms; }
void auto_gfx_presented(double now, unsigned step) { (void)now; (void)step; s_test_presents++; }

static int is(u32 x, u32 y, int r, int g, int b)
{
    return abs(at(x, y)[0] - r) < 3 && abs(at(x, y)[1] - g) < 3 && abs(at(x, y)[2] - b) < 3;
}

int main(void)
{
    static const int heights[] = { 540, 1080, 660, 720, 480, 720 };
    setenv("PS3RECOMP_RSX_ENGINE", "dispatch", 1);
    setenv("PS3RECOMP_VK_GUEST_PROGRAMS", "1", 1);
    setenv("PS3RECOMP_GRAPHICS_CONFIG", "", 1);
    if (!getenv("PS3RECOMP_VK_WINDOW")) setenv("PS3RECOMP_VK_WINDOW", "0", 1);
    if (rsx_vulkan_backend_init(W, H, "automatic resolution synthetic") != 0) { printf("SKIP: no Vulkan device\n"); return 0; }
    CHECK(s_vk.eng_active && s_g.on, "engine and guest programs");
    if (!s_vk.eng_active || !s_g.on) return 1;

    const u32 rt = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, W, H, NULL, 0);
    const u32 out = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, W, H, NULL, 0);
    const u32 small = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, 256, 256, NULL, 0);
    const u32 z = vk_eng_depth_target_create(NULL, W, H);
    rsx_be_render_state rs; memset(&rs, 0, sizeof rs);
    rs.color_mask = 0xFFFFFFFFu;
    rsx_vertex_layout_plan lp; memset(&lp, 0, sizeof lp);
    lp.mask = 3; lp.stride = 32; lp.count = 2;
    const u32 flat = vk_eng_pipeline_create(NULL, VS, PS, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    const u32 tex = vk_eng_pipeline_create(NULL, VS, PS_TEX, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    rs.depth_test = 1; rs.depth_write = 1; rs.depth_func = 0x0201;      /* LESS */
    const u32 deep = vk_eng_pipeline_create(NULL, VS, PS, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    CHECK(rt && out && small && z && flat && tex && deep, "targets and pipelines");
    const float black[4] = { 0, 0, 0, 1 };
    rsx_be_sampler_desc sd[16]; memset(sd, 0, sizeof sd);
    sd[0].min_linear = sd[0].mag_linear = 1; sd[0].wrap_s = sd[0].wrap_t = 3; sd[0].max_aniso = 1;
    const u32 view = vk_eng_surface_view(NULL, rt, 0xAAE4, 0x85);

    for (u32 k = 0; k < sizeof heights / sizeof *heights; k++) {
        /* Half red, half green, at depth 0.5; then the size changes at the present. */
        vk_eng_clear_color(NULL, rt, black);
        vk_eng_clear_depth_stencil(NULL, z, RSX_BE_CLEAR_DEPTH | RSX_BE_CLEAR_STENCIL, 1.0f, 0);
        target(rt, z);
        quad(deep, 0.5f, 1, 0, 0);
        vk_eng_set_scissor(NULL, W / 2, 0, W / 2, H);
        quad(deep, 0.25f, 0, 1, 0);
        s_test_height = heights[k];
        vk_eng_present(NULL, rt);
        CHECK((int)s_eobj[rt].h == heights[k] && (int)s_eobj[z].h == heights[k] && (int)s_eobj[rt].w == (W * heights[k] + H / 2) / H, "targets have the new size");
        CHECK(s_eobj[small].w == 256 && s_eobj[small].h == 256, "a small target keeps its own");

        vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
        CHECK(is(200, 300, 255, 0, 0) && is(1000, 300, 0, 255, 0), "the picture survives");

        /* Depth survives: 0.4 is in front of the red half and behind the green one. */
        target(rt, z);
        quad(deep, 0.4f, 0, 0, 1);
        vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
        CHECK(is(200, 300, 0, 0, 255) && is(1000, 300, 0, 255, 0), "and so does the depth");

        /* Sampled through the view taken before, into another resized target. */
        const float p[6][3] = { {-1,-1,0.5f},{1,-1,0.5f},{-1,1,0.5f},{1,-1,0.5f},{1,1,0.5f},{-1,1,0.5f} };
        float c[6][4];
        for (int i = 0; i < 6; i++) { c[i][0] = (p[i][0] + 1) / 2; c[i][1] = (1 - p[i][1]) / 2; c[i][2] = c[i][3] = 0; }
        u32 tx[16] = { view };
        vk_eng_clear_color(NULL, out, black);
        target(out, 0);
        vk_eng_bind_textures(NULL, tx, sd, 1);
        tri(tex, p, (const float (*)[4])c, 6);
        vk_eng_bind_textures(NULL, tx, sd, 0);
        vk_eng_readback(NULL, out, 0, 0, W, H, px, W * 4);
        CHECK(is(200, 300, 0, 0, 255) && is(1000, 300, 0, 255, 0), "the resized target is sampled whole");

        /* A few frames at the new size: batches, slots and caches take turns. */
        for (int i = 0; i < 6; i++) {
            vk_eng_clear_color(NULL, rt, black);
            vk_eng_clear_depth_stencil(NULL, z, RSX_BE_CLEAR_DEPTH, 1.0f, 0);
            target(rt, z);
            quad(deep, 0.5f, 1, 1, 0);
            target(small, 0);
            vk_eng_set_viewport(NULL, 0, 0, 256, 256);
            quad(flat, 0.5f, 0, 1, 1);
            vk_eng_present(NULL, rt);
        }
        vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
        CHECK(is(5, 5, 255, 255, 0) && is(W - 6, H - 6, 255, 255, 0), "later frames fill it");
    }
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_color_target_release(NULL, rt); vk_eng_color_target_release(NULL, out);
    vk_eng_color_target_release(NULL, small); vk_eng_depth_target_release(NULL, z);
    rsx_vulkan_backend_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
