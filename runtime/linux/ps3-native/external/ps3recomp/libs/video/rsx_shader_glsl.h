/*
 * ps3recomp - HLSL -> GLSL 450 translation for the desktop OpenGL backend
 *
 * Same pipeline as MSL: glslang parses HLSL to SPIR-V, spirv-cross emits GLSL.
 * Guest HLSL often declares `Texture2D rsx_tex[16]` / `SamplerState rsx_samp[16]`.
 * spirv-cross cannot combine those arrays into plain GLSL sampler2Ds, so this
 * translator expands the arrays to rsx_texN/rsx_sampN before glslang, then
 * builds combined image samplers and emits GLSL 450 with SSO locations.
 *
 * Binding contract for the OpenGL backend:
 *   - Vertex attributes: layout(location = N) in declaration order (ATTR0..)
 *   - UBOs: std140 blocks; backend binds VPConst to binding point 0 and
 *     PSConstants to binding point 1 via glUniformBlockBinding / glBindBufferBase
 *   - Combined samplers named rsx_texN; backend assigns texture units 0..N
 * Entry point remains `main`.
 */
#ifndef PS3RECOMP_RSX_SHADER_GLSL_H
#define PS3RECOMP_RSX_SHADER_GLSL_H

#include "ps3emu/ps3types.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef RSX_SHADER_STAGE_VERTEX
#define RSX_SHADER_STAGE_VERTEX   0
#define RSX_SHADER_STAGE_FRAGMENT 1
#endif

int rsx_hlsl_to_glsl_available(void);

/* Desktop GLSL version spirv-cross emits (#version N). Default 450.
 * The OpenGL backend lowers this to the context's GLSL version so a
 * GL 4.3 driver (Intel HD 5500) is not handed #version 450. */
void rsx_hlsl_set_glsl_version(unsigned version);

int rsx_hlsl_to_glsl(const char* hlsl, int stage,
                     char* out, u32 out_size,
                     char* log, u32 log_size);

typedef struct RsxGlslCacheStats {
    u32 memory_hits;
    u32 disk_hits;
    u32 translations;
} RsxGlslCacheStats;

void rsx_hlsl_to_glsl_cache_stats(RsxGlslCacheStats* out);
void rsx_hlsl_to_glsl_cache_reset(void);

#ifdef __cplusplus
}
#endif
#endif /* PS3RECOMP_RSX_SHADER_GLSL_H */
