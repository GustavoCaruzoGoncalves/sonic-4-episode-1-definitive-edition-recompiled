/*
 * Does a draw lie wholly outside the view?
 *
 * A title that sends its scenery without testing it against the camera makes
 * the GPU transform every vertex of it to find that no triangle is on screen.
 * When the vertex program's position is an affine function of attribute 0 (and
 * of the blend weights, for a skinned mesh), the box around the mesh answers
 * for all of its vertices: a clip plane that the whole box is outside of has
 * every vertex outside, and nothing would have been rasterised.
 *
 * rsx_vp_bounds_plan keeps the instructions the position depends on and checks
 * that it is such a function. Whatever it does not understand is "no". The
 * comparison leaves a margin for the GPU rounding differently.
 */
#ifndef PS3RECOMP_RSX_VP_BOUNDS_H
#define PS3RECOMP_RSX_VP_BOUNDS_H

#include "ps3emu/ps3types.h"

#define RSX_VP_BOUNDS_OPS 48u

typedef struct rsx_vp_bounds_src {
    u8 file;                         /* 0 temp, 1 attribute, 2 constant */
    u8 neg, abs;
    s8 addr;                         /* constant indexed by a0.<addr>, or -1 */
    u16 reg;
    u8 swz[4];
} rsx_vp_bounds_src;

typedef struct rsx_vp_bounds_op {
    u8 op, sat, mask;                /* mask: bit 0 = x */
    u8 dst;                          /* temp 0..31, 32 = position, 33 = a0 */
    u8 dst2;                         /* the other destination, or 255 */
    rsx_vp_bounds_src s[3];
} rsx_vp_bounds_op;

typedef struct rsx_vp_bounds_plan {
    int ok;
    u32 n;
    s8 weight_attr, index_attr;      /* -1 when the mesh is not skinned */
    rsx_vp_bounds_op op[RSX_VP_BOUNDS_OPS];
} rsx_vp_bounds_plan;

/* What a mesh occupies, worked out once from its converted vertices. */
typedef struct rsx_mesh_bounds {
    u8 ok;
    s8 weight_attr, index_attr;      /* the attributes `bone` was read from */
    float centre[3], half[3];
    u64 bone[4][2];                  /* per weight, the bones it applies to */
} rsx_mesh_bounds;

#ifdef __cplusplus
extern "C" {
#endif
void rsx_vp_bounds_plan_init(const u8* ucode, u32 instrs, rsx_vp_bounds_plan* plan);
/* slot[a]: where attribute a sits in a vertex (in vec4), or -1. */
void rsx_mesh_bounds_init(const rsx_vp_bounds_plan* plan, const float* verts, u32 n, u32 stride_floats,
                          const s8 slot[16], rsx_mesh_bounds* out);
/* consts: 512 vec4; xf: the viewport epilogue (scale, offset vec4s).
 * `depth_planes`: near and far clip too. 1 = nothing of the mesh is in view. */
int rsx_vp_bounds_outside(const rsx_vp_bounds_plan* plan, const rsx_mesh_bounds* mesh, const float* consts,
                          const float xf[8], int depth_planes);
#ifdef __cplusplus
}
#endif
#endif
