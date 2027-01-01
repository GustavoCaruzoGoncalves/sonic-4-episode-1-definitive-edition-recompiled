#include "texture_ahead.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <pthread.h>
#endif

enum { ROOM = 2048 };          /* the most an act loads is about 1300 */
static texture_ahead s_list[ROOM];
static uint32_t s_added, s_taken;

int texture_ahead_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("PS3RECOMP_TEXTURE_AHEAD"); on = e && *e == '0' ? 0 : e && *e == 'l' ? 2 : 1; }
    return on;
}

/* The game may load from more than one thread, so adding is behind a flag. */
void texture_ahead_add(const texture_ahead* t)
{
    static unsigned char busy;
    if (!texture_ahead_on()) return;
    while (__atomic_test_and_set(&busy, __ATOMIC_ACQUIRE)) {}
    const uint32_t at = s_added;
    if (at - __atomic_load_n(&s_taken, __ATOMIC_ACQUIRE) < ROOM) {
        s_list[at % ROOM] = *t;
        __atomic_store_n(&s_added, at + 1u, __ATOMIC_RELEASE);
    }
    __atomic_clear(&busy, __ATOMIC_RELEASE);
}

int texture_ahead_take(texture_ahead* out)
{
    const uint32_t at = s_taken;
    if (at == __atomic_load_n(&s_added, __ATOMIC_ACQUIRE)) return 0;
    *out = s_list[at % ROOM];
    __atomic_store_n(&s_taken, at + 1u, __ATOMIC_RELEASE);
    return 1;
}

/* ---- names --------------------------------------------------------------- */

static const uint64_t s_game[] = {
#include "texture_ahead_list.inc"
    0
};
enum { NAMES = 16384, LEARNED = 6000 };     /* a table of open addressing, never full */
static uint64_t s_names[NAMES], s_learned[LEARNED];
static uint32_t s_learned_count, s_saved;
static char s_path[1024];

static uint64_t* name_slot(uint64_t name)
{
    uint32_t i = (uint32_t)(name >> 20) % NAMES;
    while (s_names[i] && s_names[i] != name) i = (i + 1u) % NAMES;
    return &s_names[i];
}

static void names_load(void)
{
    static int done;
    if (done) return;
    done = 1;
    for (uint32_t i = 0; s_game[i] && i < NAMES / 2; i++) *name_slot(s_game[i]) = s_game[i];
    const char* cache = getenv("PS3RECOMP_VK_PIPELINE_CACHE");
    if (!cache || !strpbrk(cache, "/\\") || !strcmp(cache, "/dev/null")) return;
    if ((size_t)snprintf(s_path, sizeof s_path, "%s.textures", cache) >= sizeof s_path) { s_path[0] = 0; return; }
    FILE* f = fopen(s_path, "rb");
    if (!f) return;
    s_learned_count = (uint32_t)fread(s_learned, sizeof *s_learned, LEARNED, f);
    fclose(f);
    s_saved = s_learned_count;
    for (uint32_t i = 0; i < s_learned_count; i++) if (s_learned[i]) *name_slot(s_learned[i]) = s_learned[i];
}

uint64_t texture_ahead_name(const uint8_t* p, uint32_t size, uint32_t format, uint32_t w, uint32_t h, uint32_t levels)
{
    enum { PIECES = 64, PIECE = 16 };
    uint64_t name = 1469598103934665603ull;
#define MIX(v) (name = (name ^ (v)) * 1099511628211ull, name ^= name >> 29)
    MIX((uint64_t)format << 32 | levels);
    MIX((uint64_t)w << 32 | h);
    const uint32_t step = size > PIECES * PIECE ? (size - PIECE) / (PIECES - 1) : PIECE;
    for (uint32_t i = 0; i < PIECES && (uint64_t)i * step + PIECE <= size; i++) {
        uint64_t v[2];
        memcpy(v, p + (size_t)i * step, sizeof v);
        MIX(v[0]); MIX(v[1]);
    }
#undef MIX
    return name ? name : 1u;
}

int texture_ahead_known(uint64_t name)
{
    names_load();
    return *name_slot(name) != 0;
}

void texture_ahead_drawn(uint64_t name)
{
    names_load();
    uint64_t* const slot = name_slot(name);
    if (*slot || s_learned_count == LEARNED) return;
    *slot = s_learned[s_learned_count++] = name;
}

static void* names_write(void* arg)
{
    const uint32_t from = (uint32_t)((uintptr_t)arg >> 16), to = (uint32_t)((uintptr_t)arg & 0xFFFFu);
    FILE* f = fopen(s_path, from ? "ab" : "wb");
    if (f) { fwrite(s_learned + from, sizeof *s_learned, to - from, f); fclose(f); }
    return NULL;
}

void texture_ahead_save(void)
{
    if (s_saved == s_learned_count || !s_path[0]) return;
    void* const what = (void*)((uintptr_t)s_saved << 16 | s_learned_count);     /* both below 65536 */
    s_saved = s_learned_count;
#ifdef __ANDROID__
    /* A memory card may take longer than a frame. (The Switch is an __ANDROID__ here too.) */
    pthread_t thread;
    if (!pthread_create(&thread, NULL, names_write, what)) { pthread_detach(thread); return; }
#endif
    names_write(what);
}
