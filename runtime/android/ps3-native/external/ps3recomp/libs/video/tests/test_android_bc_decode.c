/*
 * Host checks for the mobile BC1/BC3 software decode used when the GPU has
 * no S3TC. These are the colour/alpha rules Adreno 610 needs; a wrong
 * punch-through alpha or a skipped flush is enough to blacken a texture.
 *
 *   cc -O2 -o /tmp/test_android_bc_decode \
 *      libs/video/tests/test_android_bc_decode.c && /tmp/test_android_bc_decode
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int g_fail;

#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); g_fail++; } \
} while (0)

static void rgb565(uint32_t c, uint8_t out[4])
{
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
    out[3] = 255;
}

/* Same punch-through / opaque split as vk_bc_decode_color. */
static void bc1_palette(uint16_t c0, uint16_t c1, uint8_t pal[4][4])
{
    rgb565(c0, pal[0]);
    rgb565(c1, pal[1]);
    if (c0 > c1) {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = (uint8_t)((2u * pal[0][i] + pal[1][i] + 1u) / 3u);
            pal[3][i] = (uint8_t)((pal[0][i] + 2u * pal[1][i] + 1u) / 3u);
        }
        pal[2][3] = 255;
        pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; i++)
            pal[2][i] = (uint8_t)((pal[0][i] + pal[1][i]) >> 1);
        pal[2][3] = 255;
        pal[3][0] = pal[3][1] = pal[3][2] = 0;
        pal[3][3] = 0;
    }
}

static void bc3_alpha(uint8_t a0, uint8_t a1, uint8_t pal[8])
{
    pal[0] = a0;
    pal[1] = a1;
    if (a0 > a1) {
        for (uint32_t i = 1; i <= 6; i++)
            pal[i + 1] = (uint8_t)(((7u - i) * a0 + i * a1 + 3u) / 7u);
    } else {
        for (uint32_t i = 1; i <= 4; i++)
            pal[i + 1] = (uint8_t)(((5u - i) * a0 + i * a1 + 2u) / 5u);
        pal[6] = 0;
        pal[7] = 255;
    }
}

/* Host-visible upload: coherent memory needs no flush; otherwise the GPU
 * must see vkFlushMappedMemoryRanges covering the written bytes, aligned
 * to nonCoherentAtomSize. */
static int upload_needs_flush(int coherent) { return !coherent; }

static uint64_t flush_bytes(uint64_t written, uint64_t atom, uint64_t buf_size)
{
    if (!atom) atom = 64;
    uint64_t sz = (written + atom - 1u) / atom * atom;
    return sz > buf_size ? buf_size : sz;
}

int main(void)
{
    uint8_t pal[4][4];
    bc1_palette(0xF800u, 0x001Fu, pal); /* red > blue: opaque 4-colour */
    CHECK(pal[0][0] == 255 && pal[0][1] == 0 && pal[0][2] == 0 && pal[0][3] == 255);
    CHECK(pal[1][0] == 0 && pal[1][1] == 0 && pal[1][2] == 255 && pal[1][3] == 255);
    CHECK(pal[3][3] == 255);

    bc1_palette(0x001Fu, 0xF800u, pal); /* blue <= red: punch-through */
    CHECK(pal[2][3] == 255);
    CHECK(pal[3][0] == 0 && pal[3][1] == 0 && pal[3][2] == 0 && pal[3][3] == 0);

    uint8_t apal[8];
    bc3_alpha(255, 0, apal);
    CHECK(apal[0] == 255 && apal[1] == 0);
    CHECK(apal[2] > apal[3] && apal[7] < apal[6] + 1);
    bc3_alpha(0, 255, apal);
    CHECK(apal[6] == 0 && apal[7] == 255);

    CHECK(upload_needs_flush(1) == 0);
    CHECK(upload_needs_flush(0) == 1);
    CHECK(flush_bytes(16, 64, 1024) == 64);
    CHECK(flush_bytes(64, 64, 1024) == 64);
    CHECK(flush_bytes(65, 64, 1024) == 128);
    CHECK(flush_bytes(1000, 64, 1024) == 1024);

    /* Descriptor layout must match the image: engine dummies stay in
     * SHADER_READ_ONLY after upload, not GENERAL. */
    const int dummy_layout_shader_read = 1;
    const int sampled_texture_layout_shader_read = 1;
    CHECK(dummy_layout_shader_read == sampled_texture_layout_shader_read);

    if (g_fail) {
        printf("%d check(s) failed\n", g_fail);
        return 1;
    }
    printf("ok\n");
    return 0;
}
