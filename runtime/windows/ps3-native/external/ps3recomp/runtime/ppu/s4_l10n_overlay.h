/* Localised texts for languages the retail game does not have.
 *
 * The launcher writes a small file with the parts of USRDIR/data.cpk that change
 * for the chosen language (crate `l10n`, docs/global-localization/CONTRACT.md) and
 * names it in SONIC4_L10N_PATCH. The archive on disk is never modified: reads of
 * data.cpk get the changed bytes laid over them, in memory.
 *
 * The same file is used by the Linux, Windows and Android runtimes; a test in the
 * crate checks that the copies are identical.
 *
 * Layout, little endian:
 *   char[8] "S4LP0001"; u64 archive size; u64 offset, u64 length, u64 FNV-1a of a
 *   stretch of the archive (its table of contents), to prove it is the same one;
 *   char[16] language; u32 count; u32 0;
 *   count * { u64 archive offset, u64 length, u64 position in this file }; data.
 *
 * With files the archive does not have (docs/BETA_LEVELS.md, docs/MODS.md) the magic
 * is "S4LP0002" and u64 length, u64 0 come before the segments: the game sees an
 * archive of that length, whose end exists only here. Its data stays in the file. */
#ifndef S4_L10N_OVERLAY_H
#define S4_L10N_OVERLAY_H

#include <atomic>
#ifdef _WIN32
#include <filesystem>
#endif
#include <mutex>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct s4_overlay_t {
    uint8_t* file;
    const uint8_t* segments;
    uint32_t count;
    uint64_t size;      /* of the archive the game sees */
    FILE* data;         /* where the segments are, when they are not in memory */
    std::mutex reading;
};
static s4_overlay_t s4_overlay;
static std::atomic<bool> s4_overlay_on{false};

static uint64_t s4_overlay_le(const uint8_t* p, int n)
{
    uint64_t v = 0;
    while (n--) v = v << 8 | p[n];
    return v;
}

static int s4_overlay_seek(FILE* f, uint64_t at, int whence)
{
#ifdef _WIN32
    return _fseeki64(f, (__int64)at, whence);
#else
    return fseeko(f, (off_t)at, whence);
#endif
}

static uint64_t s4_overlay_tell(FILE* f)
{
#ifdef _WIN32
    return (uint64_t)_ftelli64(f);
#else
    return (uint64_t)ftello(f);
#endif
}

/* NULL on success, else the reason the overlay is not used. Keeps `patch` open if
 * it has to be read later; the caller sees that in s4_overlay.data. */
static const char* s4_overlay_load(FILE* patch, FILE* archive)
{
    if (s4_overlay_seek(patch, 0, SEEK_END)) return "unreadable";
    const uint64_t size = s4_overlay_tell(patch);
    uint8_t front[80];
    if (size < sizeof front || s4_overlay_seek(patch, 0, SEEK_SET) || fread(front, 1, sizeof front, patch) != sizeof front) return "bad size";
    const bool lng = !memcmp(front, "S4LP0002", 8);
    if (!lng && memcmp(front, "S4LP0001", 8)) return "unknown format";
    const uint64_t head = lng ? 80 : 64;
    const uint64_t full = s4_overlay_le(front + 8, 8), at = s4_overlay_le(front + 16, 8), len = s4_overlay_le(front + 24, 8);
    const uint64_t seen = lng ? s4_overlay_le(front + 64, 8) : full;
    const uint32_t count = (uint32_t)s4_overlay_le(front + 56, 4);
    if ((!lng && size > (64u << 20)) || seen < full || seen >> 40) return "bad size";
    if ((size - head) / 24 < count || count > (1u << 20)) return "truncated";
    const uint64_t kept = lng ? head + (uint64_t)count * 24 : size;
    uint8_t* p = (uint8_t*)malloc((size_t)kept);
    if (!p) return "out of memory";
    const char* why = NULL;
    uint8_t* toc = NULL;
    do {
        if (s4_overlay_seek(patch, 0, SEEK_SET) || fread(p, 1, (size_t)kept, patch) != kept) { why = "unreadable"; break; }
        uint64_t end = 0;
        for (uint32_t i = 0; i < count && !why; ++i) {
            const uint8_t* s = p + head + (size_t)i * 24;
            const uint64_t o = s4_overlay_le(s, 8), n = s4_overlay_le(s + 8, 8), d = s4_overlay_le(s + 16, 8);
            /* In order and apart, so that a read can stop early. */
            if (o < end || n > seen || o > seen - n || n > size || d > size - n) why = "bad segment";
            end = o + n;
        }
        if (why) break;
        if (s4_overlay_seek(archive, 0, SEEK_END) || s4_overlay_tell(archive) != full) { why = "made for another data.cpk"; break; }
        if (len > (16u << 20) || !(toc = (uint8_t*)malloc((size_t)len + 1))) { why = "bad check"; break; }
        if (s4_overlay_seek(archive, at, SEEK_SET) || fread(toc, 1, (size_t)len, archive) != len) { why = "data.cpk unreadable"; break; }
        uint64_t h = 0xcbf29ce484222325ull;
        for (uint64_t i = 0; i < len; ++i) h = (h ^ toc[i]) * 0x100000001b3ull;
        if (h != s4_overlay_le(p + 32, 8)) { why = "made for another data.cpk"; break; }
        s4_overlay.file = p;
        s4_overlay.segments = p + head;
        s4_overlay.count = count;
        s4_overlay.size = seen;
        s4_overlay.data = lng ? patch : NULL;
        fprintf(stderr, "[l10n] overlay %.16s active, %u segments, %llu bytes\n", (const char*)p + 40, count, (unsigned long long)size);
    } while (0);
    free(toc);
    if (why) free(p);
    return why;
}

static bool s4_overlay_is_archive(const char* guest_path)
{
    static const char tail[] = "/USRDIR/data.cpk";
    const size_t n = strlen(guest_path), t = sizeof tail - 1;
    return n >= t && !strcmp(guest_path + n - t, tail);
}

/* Call when the guest opens a file, before it can read from it. */
static void s4_overlay_open(const char* guest_path, FILE* f)
{
    static std::mutex once;
    static bool tried;
    if (!s4_overlay_is_archive(guest_path)) return;
    std::lock_guard<std::mutex> hold(once);
    if (tried) return;
    tried = true;
#ifdef _WIN32
    const wchar_t* path = _wgetenv(L"SONIC4_L10N_PATCH");
    FILE* patch = path && *path ? _wfopen(path, L"rb") : NULL;
#else
    const char* path = getenv("SONIC4_L10N_PATCH");
    FILE* patch = path && *path ? fopen(path, "rb") : NULL;
#endif
    if (!path || !*path) return;
    const char* why = patch ? s4_overlay_load(patch, f) : "cannot be opened";
    if (patch && s4_overlay.data != patch) fclose(patch);
    clearerr(f);
    s4_overlay_seek(f, 0, SEEK_SET);
    if (why) fprintf(stderr, "[l10n] ERROR: overlay not used (%s); the game shows its retail texts\n", why);
    s4_overlay_on.store(!why, std::memory_order_release);
}

/* The length the game has to see for a file of `size` bytes. */
static int64_t s4_overlay_size(const char* guest_path, int64_t size)
{
    if (!s4_overlay_is_archive(guest_path) || !s4_overlay_on.load(std::memory_order_acquire)) return size;
    return (int64_t)s4_overlay.size;
}

/* The same before the game has opened it. */
static int64_t s4_overlay_stat(const char* guest_path, const char* host_path, int64_t size)
{
    if (!s4_overlay_is_archive(guest_path)) return size;
#ifdef _WIN32
    FILE* f = _wfopen(std::filesystem::u8path(host_path).c_str(), L"rb");
#else
    FILE* f = fopen(host_path, "rb");
#endif
    if (f) { s4_overlay_open(guest_path, f); fclose(f); }
    return s4_overlay_size(guest_path, size);
}

/* `data` holds `n` bytes just read from offset `pos` of `guest_path`, of the `want`
 * asked for. Returns how many it holds now: more than `n` past the end of the file
 * on disk, and then the caller moves the position of the stream there. */
static size_t s4_overlay_read(const char* guest_path, int64_t pos, void* data, size_t n, size_t want)
{
    if (!s4_overlay_on.load(std::memory_order_acquire) || pos < 0 || !want || !s4_overlay_is_archive(guest_path)) return n;
    const uint64_t a = (uint64_t)pos;
    if (a >= s4_overlay.size) return n;
    if (want > s4_overlay.size - a) want = (size_t)(s4_overlay.size - a);
    if (want > n && s4_overlay.data) {      /* what no segment covers is padding */
        memset((uint8_t*)data + n, 0, want - n);
        n = want;
    }
    const uint64_t b = a + n;
    uint32_t lo = 0, hi = s4_overlay.count;
    while (lo < hi) {   /* first segment that ends after `a` */
        const uint32_t m = (lo + hi) / 2;
        const uint8_t* s = s4_overlay.segments + (size_t)m * 24;
        if (s4_overlay_le(s, 8) + s4_overlay_le(s + 8, 8) > a) hi = m; else lo = m + 1;
    }
    for (; lo < s4_overlay.count; ++lo) {
        const uint8_t* s = s4_overlay.segments + (size_t)lo * 24;
        const uint64_t o = s4_overlay_le(s, 8), e = o + s4_overlay_le(s + 8, 8);
        if (o >= b) break;
        const uint64_t from = o > a ? o : a, to = e < b ? e : b, at = s4_overlay_le(s + 16, 8) + (from - o);
        uint8_t* out = (uint8_t*)data + (from - a);
        if (!s4_overlay.data) { memcpy(out, s4_overlay.file + at, (size_t)(to - from)); continue; }
        std::lock_guard<std::mutex> hold(s4_overlay.reading);
        if (s4_overlay_seek(s4_overlay.data, at, SEEK_SET) || fread(out, 1, (size_t)(to - from), s4_overlay.data) != to - from)
            fprintf(stderr, "[l10n] ERROR: overlay data unreadable at %llu\n", (unsigned long long)at);
    }
    return n;
}

#endif
