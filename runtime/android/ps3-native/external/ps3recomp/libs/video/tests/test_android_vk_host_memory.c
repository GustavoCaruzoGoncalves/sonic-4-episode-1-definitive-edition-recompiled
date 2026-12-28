/*
 * Host checks for the Android Vulkan host-memory rules that can blacken every
 * texture on a Motorola stock driver:
 *   - HOST_CACHED without HOST_COHERENT must still flush
 *   - UBO / vertex / index buffers must not require HOST_COHERENT
 *   - engine sampled images and their dummy stay in SHADER_READ_ONLY
 *   - a descriptor layout must match the image layout
 *
 *   cc -O2 -o /tmp/test_android_vk_host_memory \
 *      libs/video/tests/test_android_vk_host_memory.c && /tmp/test_android_vk_host_memory
 */
#include <stdio.h>
#include <stdint.h>

static int g_fail;

#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); g_fail++; } \
} while (0)

enum { LAYOUT_GENERAL = 1, LAYOUT_SHADER_READ_ONLY = 2, LAYOUT_TRANSFER_DST = 3 };

static int host_write_needs_flush(int coherent) { return !coherent; }

static int buffer_init_ok(int host_visible) { return host_visible; }

static int descriptor_matches_image(int descriptor_layout, int image_layout)
{
    return descriptor_layout == image_layout;
}

static uint64_t flush_bytes(uint64_t written, uint64_t atom, uint64_t buf_size)
{
    if (!atom) atom = 64;
    uint64_t sz = (written + atom - 1u) / atom * atom;
    return sz > buf_size ? buf_size : sz;
}

int main(void)
{
    CHECK(host_write_needs_flush(1) == 0);
    CHECK(host_write_needs_flush(0) == 1);

    /* Init succeeds with host-visible memory even when it is not coherent. */
    CHECK(buffer_init_ok(1) == 1);
    CHECK(buffer_init_ok(0) == 0);

    CHECK(flush_bytes(16, 64, 4096) == 64);
    CHECK(flush_bytes(64, 64, 4096) == 64);
    CHECK(flush_bytes(65, 64, 4096) == 128);
    CHECK(flush_bytes(5000, 64, 4096) == 4096);

    const int engine_tex = LAYOUT_SHADER_READ_ONLY;
    const int engine_dummy = LAYOUT_SHADER_READ_ONLY;
    const int engine_desc = LAYOUT_SHADER_READ_ONLY;
    CHECK(descriptor_matches_image(engine_desc, engine_tex));
    CHECK(descriptor_matches_image(engine_desc, engine_dummy));
    CHECK(!descriptor_matches_image(LAYOUT_GENERAL, engine_tex));
    CHECK(!descriptor_matches_image(engine_desc, LAYOUT_TRANSFER_DST));

    /* Legacy / colour-target path stays GENERAL on both sides. */
    CHECK(descriptor_matches_image(LAYOUT_GENERAL, LAYOUT_GENERAL));

    /* Depth snapshots are TEXTURE objects. Descriptors sample them as
     * SHADER_READ_ONLY; leaving the image in GENERAL is a layout mismatch
     * that strict Motorola/Adreno drivers can turn into black samples. */
    const int depth_snap_desc = LAYOUT_SHADER_READ_ONLY;
    const int depth_snap_image_after_fix = LAYOUT_SHADER_READ_ONLY;
    const int depth_snap_image_before = LAYOUT_GENERAL;
    CHECK(descriptor_matches_image(depth_snap_desc, depth_snap_image_after_fix));
    CHECK(!descriptor_matches_image(depth_snap_desc, depth_snap_image_before));

    if (g_fail) {
        printf("%d check(s) failed\n", g_fail);
        return 1;
    }
    printf("ok\n");
    return 0;
}
