/*
 * First-launch preparation for shaders and pipelines.
 *
 * PPU and SPU code in this runtime is lifted when the host binary is built.
 * There is no runtime LLVM JIT to run before gameplay. What RPCS3 warms from
 * its shaders_cache — previously seen programs and the pipeline states that
 * used them — is the work this module persists and replays.
 *
 * It does not own a second SPIR-V store or a second VkPipelineCache. SPIR-V
 * still goes through rsx_hlsl_to_spirv (PS3RECOMP_SPIRV_CACHE). Vulkan pipeline
 * blobs still go through the backend's VkPipelineCache file. This file is the
 * list of HLSL and pipeline states those caches were built from, so the next
 * launch can rebuild the same objects before the guest starts.
 *
 * PS3RECOMP_PREP unset or 0  off. The normal build does not prepare or trace.
 * PS3RECOMP_PREP=record     record during play, do not replay
 * PS3RECOMP_PREP=1          replay, then keep recording
 * PS3RECOMP_PREP_DIR    cache directory (default: prep_cache)
 * PS3RECOMP_PREP_TRACE  unset or 0 off; 1 writes prep_cache/trace.log; or an explicit path
 * PS3RECOMP_PREP_DATA   optional data file; its size and mtime join the key
 */
#ifndef PS3RECOMP_RSX_PREP_H
#define PS3RECOMP_RSX_PREP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RsxPrepReplay {
    uint64_t key;
    uint64_t fp_hash;
    uint32_t topo_mask;
    uint32_t rt_fmt;
    uint32_t rt_count;
    uint32_t tex_used;
    uint32_t fixed;
    const void* render_state;
    uint32_t render_state_bytes;
    const void* layout;
    uint32_t layout_bytes;
    const char* vs;
    const char* ps;
} RsxPrepReplay;

/* 1 when preparation is active (record and/or replay). */
int rsx_prep_enabled(void);
/* 1 when recorded pipelines should be built before gameplay. */
int rsx_prep_replay_enabled(void);

const char* rsx_prep_dir(void);

void rsx_prep_set_elf(const char* path);
void rsx_prep_set_cpu_counts(unsigned ppu_functions, unsigned spu_images);
void rsx_prep_set_gpu(const uint8_t uuid[16], uint32_t vendor, uint32_t device,
                      uint32_t driver, uint32_t api, const char* device_name);
void rsx_prep_set_translator(const char* build_id);
void rsx_prep_set_pipeline_cache_bytes(uint64_t loaded);
/* Reject a manifest whose stored blobs are a different size. Call before load. */
void rsx_prep_expect_state(unsigned render_state_bytes, unsigned layout_bytes);
void rsx_prep_count_hit(void);

typedef void (*rsx_prep_status_fn)(const char* line);
void rsx_prep_set_status(rsx_prep_status_fn fn);

/* A backend whose list must not replace the default one, "shaders.bin". Call
 * before load. The shipped "seed.bin" is common to all. */
void rsx_prep_set_manifest(const char* name);
/* Load a compatible manifest. Returns the number of recorded pipelines.
 * A corrupt or incompatible file is renamed aside and treated as empty. */
int rsx_prep_load(void);

int rsx_prep_replay_count(void);
int rsx_prep_replay_at(unsigned index, RsxPrepReplay* out);
void rsx_prep_bind_handle(unsigned index, uint32_t handle);

/* Record one pipeline the engine actually built. handle is the backend id
 * used later by rsx_prep_note_topology. Returns 0 when stored. */
int rsx_prep_note_pipeline(uint64_t key, uint64_t fp_hash, int fixed, unsigned tex_used,
                           const void* render_state, unsigned render_state_bytes,
                           const void* layout, unsigned layout_bytes,
                           unsigned rt_fmt, unsigned rt_count,
                           const char* vs, const char* ps, unsigned handle);
void rsx_prep_note_topology(unsigned handle, unsigned topo_index);

void rsx_prep_count_failure(const char* what);

/* hit is 1 for a cache hit. dur_us is the operation time. */
void rsx_prep_event(const char* subsystem, const char* op, int hit,
                    unsigned dur_us, const char* detail);

/* draws <= 4 is an empty-scene present (the transition shape already measured). */
void rsx_prep_on_present(unsigned draws);
int rsx_prep_in_black(void);

uint64_t rsx_prep_now_us(void);

/* Optional drain breakdown. PS3RECOMP_DRAIN_PROF=1 prints one line every 60
 * presented frames with CPU time spent hashing textures, uploading them,
 * recording draws, submitting, and waiting for the GPU. */
enum {
    RSX_DPROF_TEXHASH = 0,
    RSX_DPROF_TEXUP,
    RSX_DPROF_DRAW,
    RSX_DPROF_SUBMIT,
    RSX_DPROF_WAIT,
    RSX_DPROF_PRESENT,
    RSX_DPROF_DRAIN,
    RSX_DPROF_DESC,
    RSX_DPROF_ALLOC,
    RSX_DPROF_LOOKUP,
    RSX_DPROF_COPY,
    RSX_DPROF_RP,
    RSX_DPROF_CMD,
    RSX_DPROF_N
};
int rsx_drain_prof_on(void);
void rsx_drain_prof_add(int bucket, uint64_t us);
void rsx_drain_prof_frame(void);

void rsx_prep_flush(void);

/* The frame-clock thread signals completion after the backend (and replay)
 * have finished. The main thread waits before entering the guest. */
void rsx_prep_boot_begin(void);
void rsx_prep_boot_complete(void);
int rsx_prep_wait_boot(unsigned timeout_ms);

void rsx_prep_reset_for_tests(void);

#ifdef __cplusplus
}
#endif

#endif
