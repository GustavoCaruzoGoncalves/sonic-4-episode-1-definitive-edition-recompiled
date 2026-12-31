/* The list of loaded textures (in order, whole, a full one loses only the newest) and the names of the drawn ones. */
#include "texture_ahead.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EACH = 200000 };
static void* add(void* arg)
{
    const uint32_t who = (uint32_t)(uintptr_t)arg;
    for (uint32_t i = 1; i <= EACH; i++) {
        texture_ahead_add(&(texture_ahead){ who, { i, i, i, i, i } });
        if (i % 256 == 0) sched_yield();
    }
    return NULL;
}
int main(int argc, char** argv)
{
    texture_ahead t;
    if (argc > 1) goto names;
    uint32_t last[2] = { 0, 0 }, got = 0, bad = 0;
    for (uint32_t i = 0; i < 5000; i++) texture_ahead_add(&(texture_ahead){ i, { 0 } });
    while (texture_ahead_take(&t)) bad += t.regs != got++;
    if (bad || got != 2048) { printf("FAIL full list: %u kept, %u wrong\n", got, bad); return 1; }
    pthread_t a[2];
    for (uintptr_t i = 0; i < 2; i++) pthread_create(&a[i], NULL, add, (void*)i);
    for (got = 0; last[0] < EACH - 2048 || last[1] < EACH - 2048;) {
        if (!texture_ahead_take(&t)) {
            static uint32_t idle;
            if (++idle > 200000000u) break;
            continue;
        }
        got++;
        for (int i = 0; i < TEXTURE_AHEAD_WORDS; i++) bad += t.word[i] != t.word[0];
        if (t.regs > 1 || t.word[0] <= last[t.regs]) bad++; else last[t.regs] = t.word[0];
    }
    for (int i = 0; i < 2; i++) pthread_join(a[i], NULL);
    printf("%s: %u taken, %u wrong\n", bad ? "FAIL" : "ok", got, bad);
    if (bad) return 1;

names:;
    /* argv: a second run of this program finds what the first one learned. */
    static uint8_t bytes[4096];
    char cache[64];
    snprintf(cache, sizeof cache, "./texture_ahead_test.%d", argc > 1 ? atoi(argv[1]) : 0);
    setenv("PS3RECOMP_VK_PIPELINE_CACHE", cache, 1);
    for (int i = 0; i < 4096; i++) bytes[i] = (uint8_t)(i * 7);
    const uint64_t a1 = texture_ahead_name(bytes, 4096, 0x88, 64, 64, 1), a2 = texture_ahead_name(bytes, 4096, 0x88, 32, 128, 1);
    bytes[0] ^= 1;
    const uint64_t a3 = texture_ahead_name(bytes, 4096, 0x88, 64, 64, 1), a4 = texture_ahead_name(bytes, 8, 0x88, 4, 4, 1);
    if (a1 == a2 || a1 == a3 || a2 == a3 || !a4) return puts("FAIL names"), 1;
    if (argc > 1) return texture_ahead_known(a1) && texture_ahead_known(a2) && !texture_ahead_known(a3) ? 0 : 1;
    char file[80], again[600];
    snprintf(file, sizeof file, "%s.textures", cache);
    remove(file);
    if (texture_ahead_known(a1)) return puts("FAIL known too early"), 1;
    texture_ahead_drawn(a1); texture_ahead_save();
    texture_ahead_drawn(a1); texture_ahead_drawn(a2); texture_ahead_save();
    snprintf(again, sizeof again, "%s 0", argv[0]);
    const int r = system(again);
    remove(file);
    puts(r ? "FAIL names in the file" : "ok: names");
    return r != 0;
}
