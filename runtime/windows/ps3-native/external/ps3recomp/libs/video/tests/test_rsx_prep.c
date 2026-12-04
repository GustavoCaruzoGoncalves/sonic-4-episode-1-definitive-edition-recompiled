/* Manifest round-trip, checksum recovery, and identity rejection.
 * No GPU and no guest execution. */
#include "rsx_prep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

static int g_fails;

static void expect(int cond, const char* what)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", what);
        g_fails++;
    }
}

static void write_file(const char* path, const void* bytes, size_t n)
{
    FILE* f = fopen(path, "wb");
    if (!f) { perror(path); exit(2); }
    fwrite(bytes, 1, n, f);
    fclose(f);
}

static int has_tagged(const char* dir, const char* tag)
{
#ifdef _WIN32
    char pat[600];
    snprintf(pat, sizeof pat, "%s\\shaders.bin.%s*", dir, tag);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    return 1;
#else
    (void)dir; (void)tag;
    return 0;
#endif
}

int main(void)
{
    char dir[64];
    snprintf(dir, sizeof dir, "prep_test_%u", (unsigned)GetCurrentProcessId());
    _putenv_s("PS3RECOMP_PREP", "1");
    _putenv_s("PS3RECOMP_PREP_TRACE", "0");
    _putenv_s("PS3RECOMP_PREP_DIR", dir);
    CreateDirectoryA(dir, NULL);

    char elf[128];
    snprintf(elf, sizeof elf, "%s/elf.bin", dir);
    write_file(elf, "sonic-elf", 9);

    uint8_t uuid[16];
    for (int i = 0; i < 16; i++) uuid[i] = (uint8_t)(i + 1);
    uint8_t rs[8], layout[4];
    memset(rs, 0x11, sizeof rs);
    memset(layout, 0x22, sizeof layout);

    rsx_prep_reset_for_tests();
    rsx_prep_set_elf(elf);
    rsx_prep_set_gpu(uuid, 0x10DE, 0x1234, 0x1, 0x400000, "Test GPU");
    rsx_prep_set_translator("prep-test");
    expect(rsx_prep_load() == 0, "empty manifest");

    expect(rsx_prep_note_pipeline(0xabcull, 0xdefull, 0, 3, rs, sizeof rs, layout, sizeof layout,
                                  2, 1, "void main(){vs;}", "void main(){ps;}", 7) == 0,
           "note");
    rsx_prep_note_topology(7, 3);
    rsx_prep_flush();

    rsx_prep_reset_for_tests();
    rsx_prep_set_elf(elf);
    rsx_prep_set_gpu(uuid, 0x10DE, 0x1234, 0x1, 0x400000, "Test GPU");
    rsx_prep_set_translator("prep-test");
    expect(rsx_prep_load() == 1, "warm count");
    RsxPrepReplay rec;
    expect(rsx_prep_replay_at(0, &rec) == 1, "replay");
    expect(rec.key == 0xabcull && rec.fp_hash == 0xdefull, "ids");
    expect(rec.topo_mask == (1u << 3), "topology");
    expect(rec.vs && strcmp(rec.vs, "void main(){vs;}") == 0, "vs");
    expect(rec.ps && strcmp(rec.ps, "void main(){ps;}") == 0, "ps");
    expect(memcmp(rec.render_state, rs, sizeof rs) == 0, "render state");

    char manifest[160];
    snprintf(manifest, sizeof manifest, "%s/shaders.bin", dir);
    FILE* f = fopen(manifest, "r+b");
    expect(f != NULL, "open manifest");
    if (f) {
        fseek(f, 20, SEEK_SET);
        int b = fgetc(f);
        fseek(f, 20, SEEK_SET);
        fputc(b ^ 0xFF, f);
        fclose(f);
    }
    rsx_prep_reset_for_tests();
    rsx_prep_set_elf(elf);
    rsx_prep_set_gpu(uuid, 0x10DE, 0x1234, 0x1, 0x400000, "Test GPU");
    rsx_prep_set_translator("prep-test");
    expect(rsx_prep_load() == 0, "corrupt load is empty");
    expect(has_tagged(dir, "corrupt"), "corrupt file kept");

    /* A fresh valid manifest, then a different GPU must not reuse it. */
    rsx_prep_reset_for_tests();
    rsx_prep_set_elf(elf);
    rsx_prep_set_gpu(uuid, 0x10DE, 0x1234, 0x1, 0x400000, "Test GPU");
    rsx_prep_set_translator("prep-test");
    rsx_prep_load();
    expect(rsx_prep_note_pipeline(1, 2, 1, 0, rs, sizeof rs, layout, sizeof layout,
                                  1, 1, "float4 main(){return 0;}", "float4 main(){return 0;}", 1) == 0,
           "note after recovery");
    rsx_prep_flush();
    uuid[0] ^= 0xFF;
    rsx_prep_reset_for_tests();
    rsx_prep_set_elf(elf);
    rsx_prep_set_gpu(uuid, 0x10DE, 0x1234, 0x1, 0x400000, "Other GPU");
    rsx_prep_set_translator("prep-test");
    expect(rsx_prep_load() == 0, "foreign gpu rejected");
    expect(has_tagged(dir, "rejected"), "rejected file kept");

    if (g_fails) {
        fprintf(stderr, "%d failures\n", g_fails);
        return 1;
    }
    fprintf(stderr, "rsx_prep ok\n");
    return 0;
}
