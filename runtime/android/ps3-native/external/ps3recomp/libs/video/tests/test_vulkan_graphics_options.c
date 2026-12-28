/* Vulkan engine: each graphics option changes the picture (or the work) it
 * says it does, and leaves alone what it should. One configuration per
 * process, from the environment; run it under the Khronos validation layer.
 * Synthetic: no guest memory, no game data.
 *
 *   PS3RECOMP_VK_MSAA=4 test_vulkan_graphics_options */
#ifdef NDEBUG
#undef NDEBUG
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

enum { W = 1280, H = 720 };           /* wide enough for RSX_VK_*_RES to apply */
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

int main(void)
{
    setenv("PS3RECOMP_RSX_ENGINE", "dispatch", 1);
    setenv("PS3RECOMP_VK_GUEST_PROGRAMS", "1", 1);
    if (!getenv("PS3RECOMP_VK_WINDOW")) setenv("PS3RECOMP_VK_WINDOW", "0", 1);
    char conf[64];
    snprintf(conf, sizeof conf, "graphics_options_%d.conf", (int)getpid());
    setenv("PS3RECOMP_GRAPHICS_CONFIG", conf, 1);
    if (rsx_vulkan_backend_init(W, H, "graphics options synthetic") != 0) { printf("SKIP: no Vulkan device\n"); return 0; }
    CHECK(s_vk.eng_active && s_g.on, "engine and guest programs");
    if (!s_vk.eng_active || !s_g.on) return 1;
    const int samples = s_ms.samples, async = gfx_shader_async();

    const u32 rt = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, W, H, NULL, 0);
    const u32 z = vk_eng_depth_target_create(NULL, W, H);
    rsx_be_render_state rs; memset(&rs, 0, sizeof rs);
    rs.color_mask = 0xFFFFFFFFu;
    rsx_vertex_layout_plan lp; memset(&lp, 0, sizeof lp);
    lp.mask = 3; lp.stride = 32; lp.count = 2;
    const u32 flat = vk_eng_pipeline_create(NULL, VS, PS, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    const u32 tex = vk_eng_pipeline_create(NULL, VS, PS_TEX, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    rs.depth_test = 1; rs.depth_write = 1; rs.depth_func = 0x0201;      /* LESS */
    const u32 deep = vk_eng_pipeline_create(NULL, VS, PS, &rs, &lp, 32, RSX_BE_FMT_R8G8B8A8, 1);
    CHECK(rt && z && flat && tex && deep, "targets and pipelines");
    const float black[4] = { 0, 0, 0, 1 };

    /* Shader mode. Async leaves draws out while it builds, then draws them. */
    if (async) {
        CHECK(s_as.workers == (u32)gfx_shader_workers((int)sysconf(_SC_NPROCESSORS_ONLN)), "as many workers as asked for");
        int frames = 0;
        for (; frames < 500; frames++) {
            vk_eng_clear_color(NULL, rt, black);
            target(rt, 0);
            quad(flat, 0.5f, 0, 1, 0);
            vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
            if (at(W / 2, H / 2)[1] == 255) break;
            pause_ms(2);
        }
        CHECK(frames < 500, "an async pipeline is drawn once built");
        vk_as_wait(&s_epipe[tex - 1]); vk_as_wait(&s_epipe[deep - 1]);
        printf("async: first drawn after %d frame(s), %llu draw(s) left out, %u built\n", frames, (unsigned long long)s_as.left_out, s_as.built);
    } else CHECK(!s_as.workers, "no workers in the default mode");

    /* Anti-aliasing: a slanted edge has in-between colours exactly with samples. */
    vk_eng_clear_color(NULL, rt, black);
    target(rt, 0);
    { const float p[3][3] = { {-1,-1,0.5f},{1,-0.93f,0.5f},{-1,1,0.5f} };
      const float c[3][4] = { {1,1,1,1},{1,1,1,1},{1,1,1,1} };
      tri(flat, p, c, 3); }
    vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
    u32 between = 0, levels = 0; u8 seen[256] = { 0 };
    for (u32 i = 0; i < W * H; i++) { const u8 v = px[i * 4]; if (v && v != 255) between++; if (!seen[v]++) { } }
    for (int i = 0; i < 256; i++) levels += seen[i] != 0;
    printf("msaa %dx: %u edge pixels in between, %u levels\n", samples, between, levels);
    if (!getenv("RSX_VK_TARGET_RES")) CHECK(samples > 1 ? between > 500 && levels >= 3 : between == 0, "edges smoothed exactly with MSAA");

    /* What reaches the target behind the draws survives the next pass. */
    { static u8 rows[64 * 64 * 4];
      for (u32 i = 0; i < 64 * 64; i++) { rows[i * 4] = 10; rows[i * 4 + 1] = 200; rows[i * 4 + 2] = 30; rows[i * 4 + 3] = 255; }
      vk_eng_clear_color(NULL, rt, black);
      target(rt, 0);
      const float p[3][3] = { {0.5f,0.5f,0.5f},{1,0.5f,0.5f},{1,1,0.5f} };
      const float c[3][4] = { {1,0,0,1},{1,0,0,1},{1,0,0,1} };
      tri(flat, p, c, 3);
      vk_eng_color_target_write(NULL, rt, 100, 400, 64, 64, rows, 64 * 4);
      target(rt, 0);
      tri(flat, p, c, 3);
      vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
      CHECK(at(130, 430)[1] == 200 && at(130, 430)[0] == 10, "a CPU write is kept by the next pass");
      CHECK(at(W - 20, 60)[0] == 255 && at(300, 300)[0] == 0, "and so is the drawing around it"); }

    /* Depth: read back, written from the CPU, and tested against. */
    { static float d[W * H];
      vk_eng_clear_color(NULL, rt, black);
      vk_eng_clear_depth_stencil(NULL, z, RSX_BE_CLEAR_DEPTH | RSX_BE_CLEAR_STENCIL, 1.0f, 0);
      target(rt, z);
      quad(deep, 0.5f, 1, 0, 0);
      CHECK(vk_eng_depth_readback(NULL, z, 0, 0, W, H, d, W * 4) == 0 && d[W * 300 + 300] == 0.5f, "depth read back as drawn");
      static float near[64 * 64];
      for (u32 i = 0; i < 64 * 64; i++) near[i] = 0.125f;
      CHECK(vk_eng_depth_target_write(NULL, z, 200, 200, 64, 64, near, 64 * 4) == 0, "depth written");
      target(rt, z);
      quad(deep, 0.25f, 0, 0, 1);           /* nearer than 0.5, farther than 0.125 */
      vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
      CHECK(at(230, 230)[0] == 255 && at(230, 230)[2] == 0, "depth from the CPU hides the draw");
      CHECK(at(500, 500)[0] == 0 && at(500, 500)[2] == 255, "and only there");
      CHECK(vk_eng_depth_readback(NULL, z, 0, 0, W, H, d, W * 4) == 0 && d[W * 500 + 500] == 0.25f && d[W * 230 + 230] == 0.125f,
            "depth read back after both");
      CHECK(vk_eng_depth_snapshot(NULL, z, W, H) != 0, "depth snapshot"); }

    /* Shader quality and anisotropy: a texture whose levels have their own grey. */
    { const u32 t = vk_eng_texture_create(NULL, RSX_BE_FMT_R8G8B8A8, 256, 256, 9, 1, 0xAAE4, 0x85);
      static u8 lev[256 * 256 * 4];
      for (u32 m = 0; m < 9; m++) {
          const u32 s = 256u >> m;
          for (u32 i = 0; i < s * s; i++) { lev[i * 4] = lev[i * 4 + 1] = lev[i * 4 + 2] = (u8)(m * 25u); lev[i * 4 + 3] = 255; }
          vk_eng_texture_upload(NULL, t, 0, m, s, s, lev, s * 4, s);
      }
      rsx_be_sampler_desc sd[16]; memset(sd, 0, sizeof sd);
      sd[0].min_linear = sd[0].mag_linear = sd[0].mip_present = 1;
      sd[0].wrap_s = sd[0].wrap_t = 1; sd[0].max_lod = 8.0f; sd[0].max_aniso = 1;
      u32 tx[16] = { t };
      const float p[6][3] = { {-1,-1,0.5f},{1,-1,0.5f},{-1,1,0.5f},{1,-1,0.5f},{1,1,0.5f},{-1,1,0.5f} };
      const struct { float u, v; u8 own; } shape[3] = { { 2.7f, 2.7f, 1 }, { 80.0f, 2.7f, 1 }, { 80.0f, 2.7f, 8 } };
      const char* const what[3] = { "even", "stretched", "stretched, title asks 8x" };
      u32 got[3][2];
      for (int live = 0; live < 2; live++) {
          if (live) {                        /* the player changes both while the game runs */
              FILE* f = fopen(conf, "wb");
              fputs("PS3RECOMP_VK_ANISO=16\nPS3RECOMP_VK_SHADER_QUALITY=low\nRSX_VK_SYNC=1\nVK_DRAW_BATCH_FULL_BARRIER=1\nRSX_VK_PRESENT_MODE=mailbox\nPS3RECOMP_VK_FPS=1\n", f);
              fclose(f);
              pause_ms(600);
              vk_eng_present(NULL, rt);
              CHECK(s_vk.aniso_req == 16 && s_vk.quality == GFX_QUALITY_LOW && s_vk.gpu_sync && s_vk.full_barrier && s_vk.fps_on, "live options reached the renderer");
          }
          for (int k = 0; k < 3; k++) {
              sd[0].max_aniso = shape[k].own;
              float c[6][4];
              for (int i = 0; i < 6; i++) { c[i][0] = (p[i][0] + 1) / 2 * shape[k].u * W / 256; c[i][1] = (p[i][1] + 1) / 2 * shape[k].v * H / 256; c[i][2] = c[i][3] = 0; }
              vk_eng_clear_color(NULL, rt, black);
              target(rt, 0);
              vk_eng_bind_textures(NULL, tx, sd, 1);
              tri(tex, p, (const float (*)[4])c, 6);
              vk_eng_bind_textures(NULL, tx, sd, 0);
              vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
              got[k][live] = mean(W / 4, H / 4, W * 3 / 4, H * 3 / 4, 0);
          }
      }
      for (int k = 0; k < 3; k++) printf("texture %s: grey %u (level %.2f), then forced 16x + quality low %u (level %.2f)\n",
                                         what[k], got[k][0], got[k][0] / 25.0, got[k][1], got[k][1] / 25.0);
      CHECK(got[1][1] < got[1][0] || gfx_parse(GFX_ANISO, getenv("PS3RECOMP_VK_ANISO")) >= 8, "forced anisotropy sharpens a stretched texture, live");
      if (gfx_parse(GFX_ANISO, getenv("PS3RECOMP_VK_ANISO")) == 0) CHECK(got[2][0] < got[1][0], "auto follows the title's own anisotropy");
      /* Back to asynchronous batches, several frames, so the slots take turns again. */
      { FILE* f = fopen(conf, "wb"); fputs("RSX_VK_SYNC=0\n", f); fclose(f); }
      pause_ms(600);
      for (int i = 0; i < 12; i++) {
          vk_eng_clear_color(NULL, rt, black);
          vk_eng_clear_depth_stencil(NULL, z, RSX_BE_CLEAR_DEPTH, 1.0f, 0);
          target(rt, z);
          quad(deep, 0.5f, (float)i / 12, 1, 0);
          vk_eng_present(NULL, rt);
      }
      vk_eng_readback(NULL, rt, 0, 0, W, H, px, W * 4);
      CHECK(at(640, 360)[1] == 255 && (!s_vk.gpu_sync || s_vk.strict), "back to asynchronous batches");
      vk_eng_texture_release(NULL, t); }

    remove(conf);
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_color_target_release(NULL, rt);
    vk_eng_depth_target_release(NULL, z);
    rsx_vulkan_backend_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
