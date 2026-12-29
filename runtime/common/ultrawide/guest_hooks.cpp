/* guest_hooks.cpp -- where the shared layout meets Sonic 4 Episode I
 * (NPEB00153, EBOOT 01.00).
 *
 * The game's own renderer is parametric: one structure (VIDEO) holds the
 * surface size and the aspect every projection is built from. The hooks feed it
 * the real aspect and correct the few places that assume 16:9. Nothing here
 * writes simulation state: positions, speeds, the camera and the scroll limits
 * are the ones the original code computes.
 *
 * apply_guest_hooks.py reads the SONIC4_UW_HOOK lines below to know which lifted
 * functions to route through this file.
 */
#include "ppu_recomp.h"
#include "ultrawide_state.h"

#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>

typedef void (*guest_fn)(ppu_context*);
#define SONIC4_UW_HOOK(address) \
    extern "C" void sonic4_uw_##address(ppu_context* ctx, guest_fn original)

namespace {

/* Read-only floats the video init function loads through the TOC. */
constexpr uint32_t K_WIDTH_720   = 0x0032A678;  /* 1280.0  */
constexpr uint32_t K_WIDTH_1080  = 0x0032A67C;  /* 1920.0  */
constexpr uint32_t K_ASPECT      = 0x0032A688;  /* 1.77778 */

/* The video structure. draw_w (+0x20) is only read by scroll-limit and goal
 * logic, never by drawing, so it must stay 1280. */
constexpr uint32_t VIDEO         = 0x003C98B8;
constexpr uint32_t VIDEO_SURF_W  = VIDEO + 0x00;
constexpr uint32_t VIDEO_DRAW_W  = VIDEO + 0x20;
constexpr uint32_t VIDEO_ASPECT  = VIDEO + 0x28;

/* Object system: the rectangle outside which objects and tiles are skipped. */
constexpr uint32_t OBJ_VIEW_W    = 0x003C4EA8 + 0x38;  /* s16, 383: the screen  */
constexpr uint32_t OBJ_CLIP_W    = 0x003C4EA8 + 0x3C;  /* s16, 383: the culling */
constexpr uint32_t OBJ_CLIP_X    = 0x003C4EA8 + 0x5C;  /* s32, 20.12            */

constexpr uint32_t STAGE_MAP_W   = 0x003C3E5C + 0x40;  /* u16, blocks of 64     */

/* Stage number, and the table that gives the zone of each stage. */
constexpr uint32_t STAGE_ID      = 0x003C5684 + 0x18;  /* u16 */
constexpr uint32_t STAGE_ZONES   = 0x0024DF28;         /* u32 per stage */
constexpr uint32_t ZONE_SPECIAL  = 5;

/* Tile blocks (64 units) drawn across the screen by each map layer. */
constexpr uint32_t TILES_ACROSS  = 0x003C41AC + 0x0C;
constexpr uint32_t TILES_MARGIN  = 0x003C41AC + 0x08;  /* more at each side */

/* Cameras: 0 follows the action (6 and 7 copy it), 1 is only for the distant 3D
 * backdrop, 2-5 are the parallax tile layers. The rest is drawn with the
 * projection of camera 0; a layer only contributes its own view matrix. */
constexpr uint32_t CAMERAS       = 0x003C49FC;
constexpr int      CAMERA_COUNT  = 8;
constexpr int      BACKDROP_CAMERA = 1;
constexpr int      LAYER_FIRST   = 2;
constexpr int      LAYER_LAST    = 5;
constexpr uint32_t LAYER_CAMERAS = 0x0025615C;  /* u32 camera of each drawn layer */
constexpr uint32_t CAM_X         = 0x004;
constexpr uint32_t CAM_PERSP     = 0x150;
constexpr uint32_t CAM_ORTHO     = 0x190;
constexpr uint32_t CAM_VIEW      = 0x1D0;
constexpr uint32_t CAM_LEFT      = 0x224;
constexpr uint32_t CAM_RIGHT     = 0x228;
constexpr uint32_t CAM_TOP       = 0x22C;  /* sign differs between cameras */
constexpr uint32_t CAM_ASPECT    = 0x23C;  /* copied from VIDEO_ASPECT on creation */

float load_f32(uint32_t address)
{
    const uint32_t bits = vm_read32(address);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

void store_f32(uint32_t address, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, 4);
    vm_write32(address, bits);
}

bool in_special_stage()
{
    return vm_read32(STAGE_ZONES + 4u * vm_read16(STAGE_ID)) == ZONE_SPECIAL;
}

/* The video structure exists once the original init has run. */
bool g_video_ready;

/* Follow the output. Cheap enough for every call that starts a projection. */
dl_layout sync_layout()
{
    const dl_layout layout = ultrawide_layout();
    if (g_video_ready && load_f32(VIDEO_ASPECT) != layout.aspect) {
        store_f32(VIDEO_ASPECT, layout.aspect);
        ultrawide_set_guest_aspect(layout.aspect);
    }
    return layout;
}

/* Something drawn every frame while it is on screen. */
class seen_recently {
public:
    void mark() { m_at = clock::now(); }
    bool operator()() const { return clock::now() - m_at < std::chrono::milliseconds(100); }
private:
    using clock = std::chrono::steady_clock;
    clock::time_point m_at{};
};
seen_recently g_world_map;

/* A band across the picture, such as the one the help text scrolls along. */
struct { seen_recently seen; float top, bottom; } g_band;

/* The game corrects its 4:3-authored sprites for 16:9 with an anchor per
 * sprite; this continues the same correction from 16:9 to the real aspect. */
void anchored_sprites(ppu_context* ctx, guest_fn original, uint32_t stride)
{
    const uint32_t vertices = (uint32_t)ctx->gpr[3];
    const uint32_t count    = (uint32_t)ctx->gpr[4];
    const uint32_t anchor   = (uint32_t)ctx->gpr[5];
    const uint32_t return_address = (uint32_t)ctx->lr;
    original(ctx);

    const dl_layout layout = ultrawide_layout();
    if (layout.ui_extra <= 0.0f || count == 0) return;
    float left = load_f32(vertices), right = left;
    float top = load_f32(vertices + 4), bottom = top;
    for (uint32_t i = 1; i < count; i++) {
        const float x = load_f32(vertices + i * stride), y = load_f32(vertices + i * stride + 4);
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
    }

    if (anchor == DL_ANCHOR_STRETCH && bottom - top < 64.0f) {
        g_band.seen.mark();
        g_band.top = top;
        g_band.bottom = bottom;
    }
    const float middle = (top + bottom) * 0.5f;
    const bool scrolling_text = g_band.seen() && middle > g_band.top && middle < g_band.bottom &&
                                (anchor == DL_ANCHOR_LEFT ||
                                 (anchor == DL_ANCHOR_CENTRE && right - left > 512.0f &&
                                  left != 0.0f));
    /* The zone cursor. The texts of the same screen come from another caller. */
    const bool map_cursor = anchor == DL_ANCHOR_CENTRE && g_world_map() &&
                            (return_address == 0x001F2A94 || return_address == 0x001F2E84);

    dl_move move;
    if (map_cursor) {
        /* Point sprites carry their size elsewhere; their centre is enough. */
        move = dl_spread_sprite(&layout, left, right);
        const float down = (middle - DL_REF_H * 0.5f) * (layout.widen - 1.0f);
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t y = vertices + i * stride + 4;
            store_f32(y, load_f32(y) + down);
        }
    } else if (scrolling_text) {
        move = dl_spread_sprite(&layout, left, right);
    } else {
        move = dl_place_sprite(&layout, (int)anchor, left, right, top, bottom);
    }
    if (move.scale == 1.0f && move.move == 0.0f) return;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t x = vertices + i * stride;
        store_f32(x, load_f32(x) * move.scale + move.move);
        if (move.scale_y != 1.0f)
            store_f32(x + 4, (load_f32(x + 4) - DL_REF_H * 0.5f) * move.scale_y + DL_REF_H * 0.5f);
    }
}

/* How far the wide picture is moved sideways this frame, in world units. */
struct scene_shift {
    float half_wide;   /* half of the visible width             */
    float near;        /* the stage: never look past its ends    */
    float x;           /* the game camera                        */
    float map_w;
};

bool current_shift(const dl_layout& layout, scene_shift* out)
{
    if (layout.widen <= 1.0f) return false;
    /* A special stage turns around the player: it has no left or right end. */
    if (in_special_stage()) return false;
    const uint32_t cameras = vm_read32(CAMERAS);
    const uint32_t camera = cameras ? vm_read32(cameras) : 0;
    const float map_w = (float)vm_read16(STAGE_MAP_W) * 64.0f;
    if (!camera || map_w <= 0.0f) return false;
    out->half_wide = load_f32(camera + CAM_RIGHT);
    if (!(out->half_wide > 0.0f)) return false;
    const float half_ref = out->half_wide / layout.widen;
    const float x = load_f32(camera + CAM_X);
    out->near = dl_edge_shift(x, half_ref, layout.widen, map_w);
    out->x = x;
    out->map_w = map_w;
    return true;
}

/* The same for each parallax layer, set with the camera matrices. */
float g_layer_shift[CAMERA_COUNT];

/* Where the game puts a layer camera when the main camera is at x. */
float layer_x(ppu_context* ctx, uint32_t camera, int layer, float x)
{
    const uint64_t stack = ctx->gpr[1], link = ctx->lr;
    const uint32_t in = (uint32_t)stack - 0x40, out = in + 0x10;
    store_f32(in, x);
    vm_write32(in + 4, vm_read32(camera + CAM_X + 4));
    vm_write32(in + 8, vm_read32(camera + CAM_X + 8));
    ctx->gpr[1] = stack - 0xC0;
    ctx->gpr[3] = ctx->gpr[4] = in;
    ctx->gpr[5] = ctx->gpr[6] = out;
    ctx->gpr[7] = (uint64_t)layer;
    func_000B917C(ctx);
    ctx->gpr[1] = stack;
    ctx->lr = link;
    return load_f32(out);
}

float layer_shift(ppu_context* ctx, const dl_layout& layout, const scene_shift& scene,
                  uint32_t main_camera, uint32_t layer_camera, int layer)
{
    constexpr float FAR_AWAY = 1.0e6f;
    const float half_ref = scene.half_wide / layout.widen;
    const float now = load_f32(layer_camera + CAM_X);
    const float first = layer_x(ctx, main_camera, layer, -FAR_AWAY);
    const float last = layer_x(ctx, main_camera, layer, FAR_AWAY);
    if (last - first > FAR_AWAY * 0.1f)   /* an endless layer has no ends to keep inside */
        return layer_x(ctx, main_camera, layer, scene.x + scene.near) - now;
    if (last <= first)                          /* placed by a script, not by the camera */
        return dl_parallax_shift(scene.x, half_ref, layout.widen, scene.map_w);
    return dl_layer_centre(first, last, scene.x + scene.near, half_ref, layout.widen, scene.map_w) - now;
}

/* A view matrix is rebuilt only on frames the game is not paused, so the value
 * it had is put back before the original runs and the shift is never added to
 * itself. */
struct moved_view { uint32_t address; uint32_t original; uint32_t written; };
moved_view g_moved[CAMERA_COUNT];

/* Give a camera whose matrices were built for another aspect the current one. */
void fit_projection(uint32_t camera, float aspect)
{
    const float half_w = load_f32(camera + CAM_RIGHT);
    const float wanted = std::fabs(load_f32(camera + CAM_TOP)) * aspect;
    if (!(half_w > 0.0f) || !(wanted > 0.0f) || std::fabs(half_w / wanted - 1.0f) < 0.001f) return;
    const float scale = half_w / wanted;
    store_f32(camera + CAM_PERSP, load_f32(camera + CAM_PERSP) * scale);
    store_f32(camera + CAM_ORTHO, load_f32(camera + CAM_ORTHO) * scale);
    store_f32(camera + CAM_LEFT, -wanted);
    store_f32(camera + CAM_RIGHT, wanted);
    store_f32(camera + CAM_ORTHO + 0x30, 0.0f);
    store_f32(camera + CAM_PERSP + 0x20, 0.0f);
}

} // namespace

/* Video init. The colour surfaces are created here, so this is the one moment
 * their width can follow the output. */
SONIC4_UW_HOOK(001459CC)
{
    /* The window belongs to another thread; it is normally open long before. */
    for (int i = 0; i < 500 && !ultrawide_output_known(); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const dl_layout layout = ultrawide_layout();
    store_f32(K_WIDTH_720,  (float)dl_render_width(720, layout.aspect));
    store_f32(K_WIDTH_1080, (float)dl_render_width(1080, layout.aspect));
    store_f32(K_ASPECT, layout.aspect);
    original(ctx);
    store_f32(VIDEO_DRAW_W, DL_REF_W);
    ultrawide_set_guest_aspect(layout.aspect);
    g_video_ready = true;
}

namespace {
/* The world map is one still panorama painted for exactly 16:9: there is
 * nothing beyond its sides to reveal. It is enlarged evenly until it spans the
 * picture; its text and icons are 2D and keep their size. */
bool is_world_map_call(uint32_t return_address)
{
    return return_address == 0x001227CC || return_address == 0x001228EC ||
           return_address == 0x0012294C || return_address == 0x00123170;
}
constexpr uint32_t WORLD_MAP_SKY_RETURN = 0x0012265C;
} // namespace

/* Orthographic projection: f1..f4 are left, right, bottom, top.
 * The 2D one is 0..1280 by 720..0: the reference picture stays centred and the
 * coordinates run on to both sides of it. */
SONIC4_UW_HOOK(0015BB2C)
{
    constexpr uint32_t UI_PROJECTION_RETURN = 0x001F02EC;
    const uint32_t return_address = (uint32_t)ctx->lr;
    if (return_address == UI_PROJECTION_RETURN) {
        const dl_layout layout = sync_layout();
        ctx->fpr[1] -= layout.ui_extra;
        ctx->fpr[2] += layout.ui_extra;
    } else if (is_world_map_call(return_address)) {
        g_world_map.mark();
        const double widen = ultrawide_layout().widen;
        for (int i = 1; i <= 4; i++) ctx->fpr[i] /= widen;
    }
    original(ctx);
}

/* Perspective projection: the sky behind the world map follows its zoom. */
SONIC4_UW_HOOK(0015BBB0)
{
    const uint32_t matrix = (uint32_t)ctx->gpr[3];
    const bool sky = (uint32_t)ctx->lr == WORLD_MAP_SKY_RETURN;
    original(ctx);
    if (!sky) return;
    const float widen = ultrawide_layout().widen;
    store_f32(matrix + 0x00, load_f32(matrix + 0x00) * widen);
    store_f32(matrix + 0x14, load_f32(matrix + 0x14) * widen);
}

SONIC4_UW_HOOK(001EDAC4) { anchored_sprites(ctx, original, 0x0C); }
SONIC4_UW_HOOK(001EDC60) { anchored_sprites(ctx, original, 0x10); }
SONIC4_UW_HOOK(001EDDFC) { anchored_sprites(ctx, original, 0x18); }

/* One more for every step inside a stage: who wants to know whether one is being played. */
extern "C" { volatile unsigned sonic4_stage_steps; }

/* Culling rectangle of the frame: widened, and moved with the picture. */
SONIC4_UW_HOOK(000C2E6C)
{
    sonic4_stage_steps = sonic4_stage_steps + 1;
    const dl_layout layout = ultrawide_layout();
    const float view = (float)(int16_t)vm_read16(OBJ_VIEW_W);
    vm_write16(OBJ_CLIP_W, (uint16_t)(int)(view * layout.widen + 0.5f));
    original(ctx);
    scene_shift shift;
    if (current_shift(layout, &shift))
        vm_write32(OBJ_CLIP_X, vm_read32(OBJ_CLIP_X) + (uint32_t)(int32_t)(shift.near * 4096.0f));
}

/* Per-frame matrices of every camera. Near a stage end the wider picture would
 * reach past it, so the projections (not the cameras) are moved sideways. */
SONIC4_UW_HOOK(000CFE54)
{
    const dl_layout layout = sync_layout();
    for (moved_view& m : g_moved) {
        if (m.address && vm_read32(m.address) == m.written) vm_write32(m.address, m.original);
        m.address = 0;
    }
    /* Cameras live as long as the stage: one made before the window was resized
     * would keep the old field of view. */
    const uint32_t cameras = vm_read32(CAMERAS);
    for (int i = 0; g_video_ready && i < CAMERA_COUNT; i++) {
        const uint32_t camera = vm_read32(cameras + 4u * (uint32_t)i);
        if (camera && load_f32(camera + CAM_ASPECT) >= DL_REF_ASPECT - 0.001f)
            store_f32(camera + CAM_ASPECT, layout.aspect);
    }
    original(ctx);
    /* While the game is paused the original leaves the projections as they were. */
    for (int i = 0; g_video_ready && i < CAMERA_COUNT; i++) {
        const uint32_t camera = vm_read32(cameras + 4u * (uint32_t)i);
        if (camera) fit_projection(camera, layout.aspect);
    }

    scene_shift shift;
    if (!current_shift(layout, &shift)) return;
    for (int i = 0; i < CAMERA_COUNT; i++) {
        const uint32_t camera = vm_read32(cameras + 4u * (uint32_t)i);
        if (!camera) continue;
        /* The backdrop is far away: moved like the stage, it would slide. */
        const float ndc = i == BACKDROP_CAMERA ? 0.0f : shift.near / shift.half_wide;
        /* Set, not added: these are zero in the matrices the game builds. */
        store_f32(camera + CAM_ORTHO + 0x30, -ndc);
        store_f32(camera + CAM_PERSP + 0x20, ndc);
        if (i < LAYER_FIRST || i > LAYER_LAST) continue;
        g_layer_shift[i] = layer_shift(ctx, layout, shift, vm_read32(cameras), camera, i);
        moved_view& m = g_moved[i];
        m.address = camera + CAM_VIEW + 0x30;
        m.original = vm_read32(m.address);
        store_f32(m.address, load_f32(m.address) - (g_layer_shift[i] - shift.near));
        m.written = vm_read32(m.address);
    }
}

/* Draws the tile blocks of one layer around the x in f1. */
SONIC4_UW_HOOK(000BA364)
{
    constexpr uint32_t LAYER_CALL_RETURN = 0x000BB0AC;
    scene_shift shift;
    if (!current_shift(ultrawide_layout(), &shift)) {
        original(ctx);
        return;
    }
    const uint32_t across = vm_read32(TILES_ACROSS);
    const float widen = ultrawide_layout().widen;
    /* As the original does: this many columns at each side of the middle one.
     * All of them grow, since far layers are drawn smaller and need the spare. */
    const uint32_t side = (across + 2u + 2u * vm_read32(TILES_MARGIN)) / 2u;
    vm_write32(TILES_ACROSS, across + 2u * ((uint32_t)std::ceil((float)side * widen) - side));
    /* The caller counts the layers in r28 and has a table with their cameras. */
    const uint32_t camera = (uint32_t)ctx->lr == LAYER_CALL_RETURN
        ? vm_read32(LAYER_CAMERAS + 4u * (uint32_t)ctx->gpr[28]) : 0;
    ctx->fpr[1] += camera >= LAYER_FIRST && camera <= LAYER_LAST ? g_layer_shift[camera] : shift.near;
    original(ctx);
    vm_write32(TILES_ACROSS, across);
}

namespace {
/* The 3D backdrop (sky, sea, distant scenery). Each piece is drawn by its own
 * function, which skips it on stretches of the stage where the foreground hides
 * it from a 16:9 picture. A wider picture still shows it at the sides there. */
constexpr uint32_t BACKDROP        = 0x003C47F8;  /* -> camera; +4 -> scroll scales */
constexpr uint32_t BACKDROP_CAM_X  = 0x60;        /* runs opposite to the stage's x */
constexpr uint32_t BACKDROP_SPIN   = 0x6C;        /* two angles, advanced per call  */
constexpr uint32_t BACKDROP_SCALE  = 0x08;

thread_local struct { bool drawn, elsewhere; float asked, real; } g_backdrop;

/* The piece may be skipped only where the 16:9 pictures at both sides of the
 * wide one would skip it as well. Otherwise it is drawn, in its usual place. */
void backdrop_piece(ppu_context* ctx, guest_fn original)
{
    const uint64_t object = ctx->gpr[3];
    const dl_layout layout = ultrawide_layout();
    const uint32_t camera = vm_read32(BACKDROP), scales = vm_read32(BACKDROP + 4);
    scene_shift shift;
    g_backdrop.drawn = g_backdrop.elsewhere = false;
    if (!camera || !scales || !current_shift(layout, &shift)) {
        original(ctx);
        return;
    }

    /* It scrolls with the picture, which stands still near a stage end while
     * the game camera already moves. */
    const uint32_t x_address = camera + BACKDROP_CAM_X;
    const uint32_t x_bits = vm_read32(x_address);
    const float x = load_f32(x_address) - shift.near * load_f32(scales + BACKDROP_SCALE);
    store_f32(x_address, x);
    original(ctx);
    if (g_backdrop.drawn) {
        vm_write32(x_address, x_bits);
        return;
    }
    const uint32_t spin[2] = { vm_read32(camera + BACKDROP_SPIN), vm_read32(camera + BACKDROP_SPIN + 4) };
    const float scale = load_f32(scales + BACKDROP_SCALE);
    const float extra = shift.half_wide * (1.0f - 1.0f / layout.widen);
    for (float side = -extra; !g_backdrop.drawn && side <= extra; side += 2.0f * extra) {
        g_backdrop.elsewhere = true;
        g_backdrop.real = x;
        g_backdrop.asked = x - side * scale;
        store_f32(x_address, g_backdrop.asked);
        ctx->gpr[3] = object;
        original(ctx);
        vm_write32(x_address, x_bits);
        vm_write32(camera + BACKDROP_SPIN, spin[0]);
        vm_write32(camera + BACKDROP_SPIN + 4, spin[1]);
    }
    g_backdrop.elsewhere = false;
}
} // namespace

SONIC4_UW_HOOK(000BCD40) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BCFF0) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BD14C) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BD480) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BD9D8) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BDEE8) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BE074) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BE244) { backdrop_piece(ctx, original); }
SONIC4_UW_HOOK(000BE920) { backdrop_piece(ctx, original); }


/* Translates a matrix by f1, f2, f3: every backdrop piece that is not skipped
 * gets here, and those that follow the camera pass its x in f3. */
SONIC4_UW_HOOK(0015CB2C)
{
    g_backdrop.drawn = true;
    if (g_backdrop.elsewhere && (float)ctx->fpr[3] == g_backdrop.asked) ctx->fpr[3] = g_backdrop.real;
    original(ctx);
}

/* Scales a matrix by f1, f2, f3. The backdrop of the special stages is a
 * polygon just large enough for a 16:9 picture (the game draws it at 3x). */
SONIC4_UW_HOOK(0015C778)
{
    constexpr uint32_t BACKDROP_RETURN = 0x000BE600;
    if ((uint32_t)ctx->lr == BACKDROP_RETURN && in_special_stage()) {
        const double widen = ultrawide_layout().widen;
        for (int i = 1; i <= 3; i++) ctx->fpr[i] *= widen;
    }
    original(ctx);
}
