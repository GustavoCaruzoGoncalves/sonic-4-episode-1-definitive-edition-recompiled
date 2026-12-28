/*
 * Persistent record of pipelines the game has actually used, plus the boot
 * log that distinguishes a cold launch from a warm one.
 *
 * The on-disk manifest is game-, device- and translator-specific. A mismatch
 * renames the old file aside. A failed checksum does the same. Nothing is
 * deleted. Writes go to a temporary file and replace the manifest only after
 * the temporary file is complete.
 */
#include "rsx_prep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

#define PREP_VERSION 1u
#define PREP_MAX 1024u
#define PREP_HLSL_MAX (768u * 1024u)
#define PREP_EMPTY_DRAWS 4u

static atomic_flag s_lock = ATOMIC_FLAG_INIT;
static void prep_lock(void)
{
    while (atomic_flag_test_and_set_explicit(&s_lock, memory_order_acquire)) {
#ifdef _WIN32
        Sleep(0);
#else
        /* busy */
#endif
    }
}
static void prep_unlock(void)
{
    atomic_flag_clear_explicit(&s_lock, memory_order_release);
}

static int s_mode = -1; /* 0 off, 1 full, 2 record-only */
static int s_loaded;
static char s_mode_name[32] = "unloaded";
static char s_dir[512];
static int s_dir_ready;
static char s_translator[24];
static char s_device_name[128];
static uint8_t s_uuid[16];
static uint32_t s_vendor, s_device, s_driver, s_api;
static int s_gpu_set;
static uint8_t s_elf[32];
static int s_elf_set;
static uint64_t s_data_bytes, s_data_mtime;
static unsigned s_ppu, s_spu;
static uint64_t s_pipe_cache_bytes;
static rsx_prep_status_fn s_status;
static FILE* s_trace;
static int s_trace_ready;
static unsigned s_trace_lines;
static atomic_int s_black;
static atomic_int s_boot_ready;
static uint64_t s_black_start;
static unsigned s_black_n;
static unsigned s_failures;
static unsigned s_hits;
static unsigned s_new_compiles;

typedef struct PrepRec {
    uint64_t key, fp_hash;
    uint32_t topo_mask, rt_fmt, rt_count, tex_used, fixed, handle;
    uint32_t rs_bytes, layout_bytes;
    uint8_t* rs;
    uint8_t* layout;
    char* vs;
    char* ps;
} PrepRec;

static PrepRec s_rec[PREP_MAX];
static unsigned s_nrec;
static uint32_t s_rs_bytes, s_layout_bytes;

static int prep_mode(void)
{
    if (s_mode >= 0) return s_mode;
    const char* e = getenv("PS3RECOMP_PREP");
    if (e && (strcmp(e, "1") == 0 || strcmp(e, "full") == 0))
        s_mode = 1;
    else if (e && strcmp(e, "record") == 0)
        s_mode = 2;
    else
        s_mode = 0;
    return s_mode;
}

int rsx_prep_enabled(void) { return prep_mode() != 0; }
int rsx_prep_replay_enabled(void) { return prep_mode() == 1; }

static void prep_mkdir(const char* path)
{
#ifdef _WIN32
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0755);
#endif
}

const char* rsx_prep_dir(void)
{
    if (!s_dir_ready) {
        const char* e = getenv("PS3RECOMP_PREP_DIR");
        if (e && e[0])
            snprintf(s_dir, sizeof s_dir, "%s", e);
        else
            snprintf(s_dir, sizeof s_dir, "prep_cache");
        prep_mkdir(s_dir);
        s_dir_ready = 1;
    }
    return s_dir;
}

static char s_manifest_name[32] = "shaders.bin";

void rsx_prep_set_manifest(const char* name)
{
    snprintf(s_manifest_name, sizeof s_manifest_name, "%s", name);
}

static void prep_path(char* out, size_t n, const char* name)
{
    snprintf(out, n, "%s/%s", rsx_prep_dir(), name);
}

uint64_t rsx_prep_now_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER freq;
    static uint64_t origin;
    LARGE_INTEGER now;
    if (!freq.QuadPart) {
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        origin = (uint64_t)now.QuadPart;
    }
    QueryPerformanceCounter(&now);
    return (uint64_t)((now.QuadPart - (LONGLONG)origin) * 1000000.0 / (double)freq.QuadPart);
#else
    static uint64_t origin;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t us = (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;
    if (!origin) origin = us;
    return us - origin;
#endif
}

static uint32_t prep_crc(const void* data, size_t n)
{
    static uint32_t table[256];
    static int ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int b = 0; b < 8; b++)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; i++)
        c = table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void sha256(const uint8_t* msg, size_t len, uint8_t out[32])
{
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t h0=0x6a09e667, h1=0xbb67ae85, h2=0x3c6ef372, h3=0xa54ff53a;
    uint32_t h4=0x510e527f, h5=0x9b05688c, h6=0x1f83d9ab, h7=0x5be0cd19;
    size_t nbits_pad = (len + 9 + 63) & ~(size_t)63;
    uint8_t* buf = (uint8_t*)calloc(1, nbits_pad ? nbits_pad : 64);
    if (!buf) { memset(out, 0, 32); return; }
    if (len) memcpy(buf, msg, len);
    buf[len] = 0x80;
    uint64_t bits = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++)
        buf[nbits_pad - 1 - i] = (uint8_t)(bits >> (8 * i));
    for (size_t off = 0; off < nbits_pad; off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            const uint8_t* p = buf + off + i * 4;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = (w[i-15] >> 7 | w[i-15] << 25) ^ (w[i-15] >> 18 | w[i-15] << 14) ^ (w[i-15] >> 3);
            uint32_t s1 = (w[i-2] >> 17 | w[i-2] << 15) ^ (w[i-2] >> 19 | w[i-2] << 13) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h0,b=h1,c=h2,d=h3,e=h4,f=h5,g=h6,hh=h7;
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = (e >> 6 | e << 26) ^ (e >> 11 | e << 21) ^ (e >> 25 | e << 7);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = (a >> 2 | a << 30) ^ (a >> 13 | a << 19) ^ (a >> 22 | a << 10);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h0+=a; h1+=b; h2+=c; h3+=d; h4+=e; h5+=f; h6+=g; h7+=hh;
    }
    free(buf);
    uint32_t hs[8] = {h0,h1,h2,h3,h4,h5,h6,h7};
    for (int i = 0; i < 8; i++) {
        out[i*4] = (uint8_t)(hs[i] >> 24);
        out[i*4+1] = (uint8_t)(hs[i] >> 16);
        out[i*4+2] = (uint8_t)(hs[i] >> 8);
        out[i*4+3] = (uint8_t)hs[i];
    }
}

static int sha256_file(const char* path, uint8_t out[32])
{
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz < 0 || sz > 512L * 1024L * 1024L) { fclose(f); return -1; }
    rewind(f);
    uint8_t* buf = (uint8_t*)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return -1; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) { free(buf); return -1; }
    sha256(buf, n, out);
    free(buf);
    return 0;
}

static const char* prep_platform(void)
{
#if defined(_WIN32) && (defined(_M_ARM64) || defined(__aarch64__))
    return "win-arm64";
#elif defined(_WIN32)
    return "win-x64";
#elif defined(__ANDROID__)
    return "android";
#else
    return "other";
#endif
}

void rsx_prep_set_elf(const char* path)
{
    memset(s_elf, 0, sizeof s_elf);
    s_elf_set = 0;
    s_data_bytes = 0;
    s_data_mtime = 0;
    if (!path || !path[0]) return;
    if (sha256_file(path, s_elf) == 0) s_elf_set = 1;
    const char* data = getenv("PS3RECOMP_PREP_DATA");
    if (data && data[0]) {
#ifdef _WIN32
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (GetFileAttributesExA(data, GetFileExInfoStandard, &a)) {
            s_data_bytes = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
            ULARGE_INTEGER mt;
            mt.LowPart = a.ftLastWriteTime.dwLowDateTime;
            mt.HighPart = a.ftLastWriteTime.dwHighDateTime;
            s_data_mtime = mt.QuadPart;
        }
#else
        struct stat st;
        if (stat(data, &st) == 0) {
            s_data_bytes = (uint64_t)st.st_size;
            s_data_mtime = (uint64_t)st.st_mtime;
        }
#endif
    }
}

void rsx_prep_set_cpu_counts(unsigned ppu_functions, unsigned spu_images)
{
    s_ppu = ppu_functions;
    s_spu = spu_images;
}

void rsx_prep_set_gpu(const uint8_t uuid[16], uint32_t vendor, uint32_t device,
                      uint32_t driver, uint32_t api, const char* device_name)
{
    if (uuid) memcpy(s_uuid, uuid, 16);
    s_vendor = vendor;
    s_device = device;
    s_driver = driver;
    s_api = api;
    snprintf(s_device_name, sizeof s_device_name, "%s", device_name ? device_name : "");
    s_gpu_set = 1;
}

void rsx_prep_set_translator(const char* build_id)
{
    snprintf(s_translator, sizeof s_translator, "%s", build_id ? build_id : "");
}

void rsx_prep_set_pipeline_cache_bytes(uint64_t loaded)
{
    s_pipe_cache_bytes = loaded;
}

void rsx_prep_expect_state(unsigned render_state_bytes, unsigned layout_bytes)
{
    if (!s_loaded) {
        s_rs_bytes = render_state_bytes;
        s_layout_bytes = layout_bytes;
    }
}

void rsx_prep_set_status(rsx_prep_status_fn fn) { s_status = fn; }

static void prep_say(const char* line)
{
    fprintf(stderr, "%s\n", line);
    if (s_status) s_status(line);
}

static void prep_trace_open(void)
{
    if (s_trace_ready) return;
    s_trace_ready = 1;
    const char* e = getenv("PS3RECOMP_PREP_TRACE");
    if (!e || !e[0] || (e[0] == '0' && !e[1])) return;
    char path[600];
    if (strcmp(e, "1") != 0)
        snprintf(path, sizeof path, "%s", e);
    else
        prep_path(path, sizeof path, "trace.log");
    s_trace = fopen(path, "a");
    if (!s_trace) return;
    setvbuf(s_trace, NULL, _IOFBF, 1 << 20);
    if (ftell(s_trace) == 0)
        fprintf(s_trace, "t_us,tid,subsystem,op,hit,dur_us,black,detail\n");
}

void rsx_prep_event(const char* subsystem, const char* op, int hit,
                    unsigned dur_us, const char* detail)
{
    if (!rsx_prep_enabled()) return;
    prep_trace_open();
    if (!s_trace) return;
    unsigned tid = 0;
#ifdef _WIN32
    tid = GetCurrentThreadId();
#endif
    prep_lock();
    fprintf(s_trace, "%llu,%u,%s,%s,%d,%u,%d,%s\n",
            (unsigned long long)rsx_prep_now_us(), tid,
            subsystem ? subsystem : "", op ? op : "", hit ? 1 : 0, dur_us,
            atomic_load_explicit(&s_black, memory_order_relaxed) ? 1 : 0,
            detail ? detail : "");
    if ((++s_trace_lines % 120u) == 0u) fflush(s_trace);
    prep_unlock();
}

int rsx_prep_in_black(void)
{
    return atomic_load_explicit(&s_black, memory_order_relaxed);
}

void rsx_prep_on_present(unsigned draws)
{
    if (!rsx_prep_enabled()) return;
    const int empty = draws <= PREP_EMPTY_DRAWS;
    const uint64_t now = rsx_prep_now_us();
    if (empty) {
        if (!s_black_n) s_black_start = now;
        s_black_n++;
    } else if (s_black_n) {
        char detail[80];
        snprintf(detail, sizeof detail, "frames=%u dur_us=%llu", s_black_n,
                 (unsigned long long)(now - s_black_start));
        rsx_prep_event("present", "empty-run", 1,
                       (unsigned)(now - s_black_start), detail);
        s_black_n = 0;
    }
    atomic_store_explicit(&s_black, empty ? 1 : 0, memory_order_relaxed);
    char detail[32];
    snprintf(detail, sizeof detail, "draws=%u", draws);
    rsx_prep_event("present", "frame", empty ? 0 : 1, 0, detail);
}

static void prep_free_rec(PrepRec* r)
{
    free(r->rs);
    free(r->layout);
    free(r->vs);
    free(r->ps);
    memset(r, 0, sizeof *r);
}

static void prep_free_all(void)
{
    for (unsigned i = 0; i < s_nrec; i++) prep_free_rec(&s_rec[i]);
    s_nrec = 0;
    s_rs_bytes = 0;
    s_layout_bytes = 0;
}

#pragma pack(push, 1)
typedef struct PrepFileHeader {
    char magic[4];
    uint32_t version;
    uint32_t count;
    uint32_t rs_bytes;
    uint32_t layout_bytes;
    uint32_t vendor, device, driver, api;
    uint8_t uuid[16];
    uint8_t elf[32];
    char translator[24];
    char platform[16];
    uint64_t data_bytes, data_mtime;
    uint32_t crc;
} PrepFileHeader;
#pragma pack(pop)

static char s_manifest[600];

static void prep_quarantine(const char* path, const char* tag)
{
    char dest[700];
    snprintf(dest, sizeof dest, "%s.%s-%llu", path, tag,
             (unsigned long long)rsx_prep_now_us());
    rename(path, dest);
    fprintf(stderr, "[prep] kept previous manifest as %s\n", dest);
}

static int prep_header_ok(const PrepFileHeader* h, char* why, size_t why_n)
{
    if (memcmp(h->magic, "PRE1", 4) != 0 || h->version != PREP_VERSION) {
        snprintf(why, why_n, "version");
        return 0;
    }
    if (h->rs_bytes == 0 || h->rs_bytes > 4096 || h->layout_bytes == 0 || h->layout_bytes > 4096) {
        snprintf(why, why_n, "state-size");
        return 0;
    }
    if (s_rs_bytes && h->rs_bytes != s_rs_bytes) {
        snprintf(why, why_n, "render-state");
        return 0;
    }
    if (s_layout_bytes && h->layout_bytes != s_layout_bytes) {
        snprintf(why, why_n, "layout");
        return 0;
    }
    /* A list shipped with the game is plain HLSL and state: it belongs to no
     * device, driver or build of the translator. */
    const int shipped = strcmp(h->platform, "any") == 0;
    if (!shipped && strcmp(h->platform, prep_platform()) != 0) {
        snprintf(why, why_n, "platform");
        return 0;
    }
    if (!shipped && s_translator[0] && strncmp(h->translator, s_translator, sizeof h->translator) != 0) {
        snprintf(why, why_n, "translator");
        return 0;
    }
    if (!shipped && s_gpu_set && memcmp(h->uuid, s_uuid, 16) != 0) {
        snprintf(why, why_n, "gpu");
        return 0;
    }
    if (s_elf_set && memcmp(h->elf, s_elf, 32) != 0) {
        snprintf(why, why_n, "executable");
        return 0;
    }
    if ((s_data_bytes || h->data_bytes) &&
        (h->data_bytes != s_data_bytes || h->data_mtime != s_data_mtime)) {
        snprintf(why, why_n, "data-file");
        return 0;
    }
    return 1;
}

static int prep_write_cpu(void)
{
    char path[600];
    prep_path(path, sizeof path, "ppu.txt");
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "model=ahead-of-time\nfunctions=%u\ncompiled_this_launch=0\n"
               "reason=PPU code is lifted into the host binary at build time. "
               "There is no runtime recompiler to run before gameplay.\n", s_ppu);
    fclose(f);
    prep_path(path, sizeof path, "spu.txt");
    f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "model=ahead-of-time\nimages=%u\ncompiled_this_launch=0\n"
               "reason=SPU programs are lifted into the host binary. An image that "
               "was not lifted cannot be compiled at launch; it is a missing build input.\n",
            s_spu);
    fclose(f);
    return 0;
}

static void prep_summary(void)
{
    char path[600];
    prep_path(path, sizeof path, "summary.txt");
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "mode=%s\nplatform=%s\nppu_functions=%u\nspu_images=%u\n"
               "pipelines=%u\nreplay=%s\nfailures=%u\ncache_hits=%u\nnew_compilations=%u\n"
               "vulkan_pipeline_cache_bytes=%llu\ncompute_pipelines=none\n"
               "device=%s\nvendor=0x%X\ndevice_id=0x%X\ndriver=0x%X\napi=0x%X\n"
               "translator=%s\nelf_hashed=%d\ndata_bytes=%llu\n",
            s_mode_name, prep_platform(), s_ppu, s_spu, s_nrec,
            rsx_prep_replay_enabled() ? "yes" : "no",
            s_failures, s_hits, s_new_compiles,
            (unsigned long long)s_pipe_cache_bytes,
            s_device_name, s_vendor, s_device, s_driver, s_api,
            s_translator, s_elf_set, (unsigned long long)s_data_bytes);
    fclose(f);
}

static int prep_flush_locked(void)
{
    if (!rsx_prep_enabled()) return 0;
    prep_path(s_manifest, sizeof s_manifest, s_manifest_name);
    char tmp[640];
    snprintf(tmp, sizeof tmp, "%s.tmp", s_manifest);
    FILE* f = fopen(tmp, "wb");
    if (!f) return -1;
    PrepFileHeader h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "PRE1", 4);
    h.version = PREP_VERSION;
    h.count = s_nrec;
    h.rs_bytes = s_rs_bytes;
    h.layout_bytes = s_layout_bytes;
    h.vendor = s_vendor;
    h.device = s_device;
    h.driver = s_driver;
    h.api = s_api;
    memcpy(h.uuid, s_uuid, 16);
    memcpy(h.elf, s_elf, 32);
    memcpy(h.translator, s_translator, sizeof h.translator);
    snprintf(h.platform, sizeof h.platform, "%s", prep_platform());
    h.data_bytes = s_data_bytes;
    h.data_mtime = s_data_mtime;
    h.crc = 0;
    h.crc = prep_crc(&h, sizeof h);
    int ok = fwrite(&h, sizeof h, 1, f) == 1;
    for (unsigned i = 0; ok && i < s_nrec; i++) {
        PrepRec* r = &s_rec[i];
        uint32_t vs_len = (uint32_t)strlen(r->vs) + 1u;
        uint32_t ps_len = (uint32_t)strlen(r->ps) + 1u;
        uint32_t blob = 36u + r->rs_bytes + r->layout_bytes + 8u + vs_len + ps_len;
        uint8_t* raw = (uint8_t*)malloc(blob + 4u);
        if (!raw) { ok = 0; break; }
        uint8_t* p = raw;
        memcpy(p, &r->key, 8); p += 8;
        memcpy(p, &r->fp_hash, 8); p += 8;
        memcpy(p, &r->topo_mask, 4); p += 4;
        memcpy(p, &r->rt_fmt, 4); p += 4;
        memcpy(p, &r->rt_count, 4); p += 4;
        memcpy(p, &r->tex_used, 4); p += 4;
        memcpy(p, &r->fixed, 4); p += 4;
        memcpy(p, r->rs, r->rs_bytes); p += r->rs_bytes;
        memcpy(p, r->layout, r->layout_bytes); p += r->layout_bytes;
        memcpy(p, &vs_len, 4); p += 4;
        memcpy(p, &ps_len, 4); p += 4;
        memcpy(p, r->vs, vs_len); p += vs_len;
        memcpy(p, r->ps, ps_len); p += ps_len;
        uint32_t crc = prep_crc(raw, blob);
        ok = fwrite(&blob, 4, 1, f) == 1 && fwrite(raw, blob, 1, f) == 1 &&
             fwrite(&crc, 4, 1, f) == 1;
        free(raw);
    }
    if (fclose(f) != 0) ok = 0;
    if (!ok) { remove(tmp); return -1; }
#ifdef _WIN32
    remove(s_manifest);
#endif
    if (rename(tmp, s_manifest) != 0) { remove(tmp); return -1; }
    return 0;
}

void rsx_prep_flush(void)
{
    if (!rsx_prep_enabled()) return;
    uint64_t t0 = rsx_prep_now_us();
    prep_lock();
    int rc = prep_flush_locked();
    prep_summary();
    prep_unlock();
    rsx_prep_event("cache", rc ? "manifest-fail" : "manifest-write", rc == 0,
                   (unsigned)(rsx_prep_now_us() - t0), s_manifest_name);
    if (s_trace) fflush(s_trace);
}

int rsx_prep_load(void)
{
    if (!rsx_prep_enabled()) return 0;
    prep_lock();
    if (s_loaded) {
        unsigned n = s_nrec;
        prep_unlock();
        return (int)n;
    }
    s_loaded = 1;
    prep_write_cpu();
    prep_path(s_manifest, sizeof s_manifest, s_manifest_name);
    FILE* f = fopen(s_manifest, "rb");
    int from_seed = 0, rejected = 0;
seed:
    if (!f) {
        /* Nothing usable recorded here yet: start from the shipped list. */
        char seed_path[600];
        prep_path(seed_path, sizeof seed_path, "seed.bin");
        f = fopen(seed_path, "rb");
        from_seed = f != NULL;
    }
    if (!f) {
        if (!rejected) snprintf(s_mode_name, sizeof s_mode_name, "first-launch");
        prep_summary();
        prep_unlock();
        prep_say(rejected ? "[prep] starting empty" : "[prep] first launch: no shader manifest yet");
        return 0;
    }
    PrepFileHeader h;
    char why[64] = "truncated";
    int bad = fread(&h, sizeof h, 1, f) != 1;
    if (!bad) {
        uint32_t crc = h.crc;
        h.crc = 0;
        if (prep_crc(&h, sizeof h) != crc) {
            bad = 1;
            snprintf(why, sizeof why, "checksum");
        } else if (!prep_header_ok(&h, why, sizeof why)) {
            bad = 1;
        }
    }
    if (bad) {
        fclose(f);
        if (from_seed) {
            snprintf(s_mode_name, sizeof s_mode_name, "first-launch");
            prep_unlock();
            fprintf(stderr, "[prep] shipped shader list not usable (%s)\n", why);
            return 0;
        }
        const int corrupt = strcmp(why, "checksum") == 0 || strcmp(why, "truncated") == 0;
        prep_quarantine(s_manifest, corrupt ? "corrupt" : "rejected");
        snprintf(s_mode_name, sizeof s_mode_name, "%s", corrupt ? "recovered" : "invalidated");
        fprintf(stderr, "[prep] manifest %s (%s)\n",
                corrupt ? "recovered after corruption" : "invalidated", why);
        f = NULL;
        rejected = 1;
        goto seed;
    }
    s_rs_bytes = h.rs_bytes;
    s_layout_bytes = h.layout_bytes;
    int failed = 0;
    for (uint32_t i = 0; i < h.count && i < PREP_MAX; i++) {
        uint32_t blob = 0, crc = 0;
        if (fread(&blob, 4, 1, f) != 1 || blob < 48 || blob > 4u * 1024u * 1024u) { failed = 1; break; }
        uint8_t* raw = (uint8_t*)malloc(blob);
        if (!raw || fread(raw, blob, 1, f) != 1 || fread(&crc, 4, 1, f) != 1 ||
            prep_crc(raw, blob) != crc) {
            free(raw);
            failed = 1;
            break;
        }
        PrepRec* r = &s_rec[s_nrec];
        memset(r, 0, sizeof *r);
        const uint8_t* p = raw;
        memcpy(&r->key, p, 8); p += 8;
        memcpy(&r->fp_hash, p, 8); p += 8;
        memcpy(&r->topo_mask, p, 4); p += 4;
        memcpy(&r->rt_fmt, p, 4); p += 4;
        memcpy(&r->rt_count, p, 4); p += 4;
        memcpy(&r->tex_used, p, 4); p += 4;
        memcpy(&r->fixed, p, 4); p += 4;
        r->rs_bytes = h.rs_bytes;
        r->layout_bytes = h.layout_bytes;
        r->rs = (uint8_t*)malloc(r->rs_bytes);
        r->layout = (uint8_t*)malloc(r->layout_bytes);
        if (!r->rs || !r->layout) { free(raw); failed = 1; break; }
        memcpy(r->rs, p, r->rs_bytes); p += r->rs_bytes;
        memcpy(r->layout, p, r->layout_bytes); p += r->layout_bytes;
        uint32_t vs_len = 0, ps_len = 0;
        memcpy(&vs_len, p, 4); p += 4;
        memcpy(&ps_len, p, 4); p += 4;
        if (vs_len == 0 || ps_len == 0 || vs_len > PREP_HLSL_MAX || ps_len > PREP_HLSL_MAX ||
            (size_t)(p - raw) + vs_len + ps_len != blob ||
            p[vs_len - 1] != 0 || p[vs_len + ps_len - 1] != 0) {
            free(raw);
            prep_free_rec(r);
            failed = 1;
            break;
        }
        r->vs = (char*)malloc(vs_len);
        r->ps = (char*)malloc(ps_len);
        if (!r->vs || !r->ps) { free(raw); prep_free_rec(r); failed = 1; break; }
        memcpy(r->vs, p, vs_len);
        memcpy(r->ps, p + vs_len, ps_len);
        free(raw);
        s_nrec++;
    }
    fclose(f);
    if (failed) {
        prep_free_all();
        prep_quarantine(s_manifest, "corrupt");
        snprintf(s_mode_name, sizeof s_mode_name, "recovered");
        prep_summary();
        prep_unlock();
        prep_say("[prep] manifest recovered after a corrupt record; starting empty");
        return 0;
    }
    snprintf(s_mode_name, sizeof s_mode_name, s_nrec ? "warm" : "empty");
    prep_summary();
    unsigned n = s_nrec;
    prep_unlock();
    char line[160];
    snprintf(line, sizeof line, "[prep] %s cache: %u recorded pipelines", s_mode_name, n);
    prep_say(line);
    return (int)n;
}

int rsx_prep_replay_count(void) { return (int)s_nrec; }

int rsx_prep_replay_at(unsigned index, RsxPrepReplay* out)
{
    if (!out || index >= s_nrec) return 0;
    prep_lock();
    PrepRec* r = &s_rec[index];
    memset(out, 0, sizeof *out);
    out->key = r->key;
    out->fp_hash = r->fp_hash;
    out->topo_mask = r->topo_mask;
    out->rt_fmt = r->rt_fmt;
    out->rt_count = r->rt_count;
    out->tex_used = r->tex_used;
    out->fixed = r->fixed;
    out->render_state = r->rs;
    out->render_state_bytes = r->rs_bytes;
    out->layout = r->layout;
    out->layout_bytes = r->layout_bytes;
    out->vs = r->vs;
    out->ps = r->ps;
    prep_unlock();
    return 1;
}

void rsx_prep_bind_handle(unsigned index, uint32_t handle)
{
    prep_lock();
    if (index < s_nrec) s_rec[index].handle = handle;
    prep_unlock();
}

int rsx_prep_note_pipeline(uint64_t key, uint64_t fp_hash, int fixed, unsigned tex_used,
                           const void* render_state, unsigned render_state_bytes,
                           const void* layout, unsigned layout_bytes,
                           unsigned rt_fmt, unsigned rt_count,
                           const char* vs, const char* ps, unsigned handle)
{
    if (!rsx_prep_enabled() || !vs || !ps || !render_state || !layout) return -1;
    if (!render_state_bytes || !layout_bytes) return -1;
    size_t vsn = strlen(vs), psn = strlen(ps);
    if (!vsn || !psn || vsn >= PREP_HLSL_MAX || psn >= PREP_HLSL_MAX) {
        rsx_prep_count_failure("hlsl-size");
        return -1;
    }
    prep_lock();
    if (!s_rs_bytes) s_rs_bytes = render_state_bytes;
    if (!s_layout_bytes) s_layout_bytes = layout_bytes;
    if (render_state_bytes != s_rs_bytes || layout_bytes != s_layout_bytes) {
        prep_unlock();
        rsx_prep_count_failure("state-size");
        return -1;
    }
    for (unsigned i = 0; i < s_nrec; i++) {
        if (s_rec[i].key == key) {
            s_rec[i].handle = handle;
            prep_unlock();
            return 0;
        }
    }
    if (s_nrec >= PREP_MAX) {
        prep_unlock();
        rsx_prep_count_failure("manifest-full");
        return -1;
    }
    PrepRec* r = &s_rec[s_nrec];
    memset(r, 0, sizeof *r);
    r->key = key;
    r->fp_hash = fp_hash;
    r->rt_fmt = rt_fmt;
    r->rt_count = rt_count;
    r->tex_used = tex_used;
    r->fixed = fixed ? 1u : 0u;
    r->handle = handle;
    r->rs_bytes = render_state_bytes;
    r->layout_bytes = layout_bytes;
    r->rs = (uint8_t*)malloc(render_state_bytes);
    r->layout = (uint8_t*)malloc(layout_bytes);
    r->vs = (char*)malloc(vsn + 1u);
    r->ps = (char*)malloc(psn + 1u);
    if (!r->rs || !r->layout || !r->vs || !r->ps) {
        prep_free_rec(r);
        prep_unlock();
        rsx_prep_count_failure("nomem");
        return -1;
    }
    memcpy(r->rs, render_state, render_state_bytes);
    memcpy(r->layout, layout, layout_bytes);
    memcpy(r->vs, vs, vsn + 1u);
    memcpy(r->ps, ps, psn + 1u);
    s_nrec++;
    s_new_compiles++;
    int rc = prep_flush_locked();
    prep_unlock();
    if (rc) rsx_prep_count_failure("manifest-write");
    return 0;
}

void rsx_prep_note_topology(unsigned handle, unsigned topo_index)
{
    if (!rsx_prep_enabled() || !handle || topo_index >= 32u) return;
    prep_lock();
    int dirty = 0;
    for (unsigned i = 0; i < s_nrec; i++) {
        if (s_rec[i].handle != handle) continue;
        uint32_t bit = 1u << topo_index;
        if ((s_rec[i].topo_mask & bit) == 0) {
            s_rec[i].topo_mask |= bit;
            dirty = 1;
        }
        break;
    }
    if (dirty) prep_flush_locked();
    prep_unlock();
}

void rsx_prep_count_failure(const char* what)
{
    if (!rsx_prep_enabled()) return;
    prep_lock();
    s_failures++;
    prep_unlock();
    rsx_prep_event("prep", "failure", 0, 0, what ? what : "");
}

void rsx_prep_boot_begin(void)
{
    if (!rsx_prep_enabled()) {
        atomic_store(&s_boot_ready, 1);
        return;
    }
    atomic_store(&s_boot_ready, 0);
}

void rsx_prep_boot_complete(void)
{
    atomic_store(&s_boot_ready, 1);
}

int rsx_prep_wait_boot(unsigned timeout_ms)
{
    unsigned waited = 0;
    while (!atomic_load(&s_boot_ready)) {
        if (waited >= timeout_ms) return 0;
#ifdef _WIN32
        Sleep(10);
#else
        usleep(10000);
#endif
        waited += 10;
    }
    return 1;
}

void rsx_prep_reset_for_tests(void)
{
    prep_lock();
    prep_free_all();
    s_loaded = 0;
    s_failures = 0;
    s_hits = 0;
    s_new_compiles = 0;
    s_gpu_set = 0;
    s_elf_set = 0;
    s_dir_ready = 0;
    s_mode = -1;
    s_vendor = s_device = s_driver = s_api = 0;
    memset(s_uuid, 0, sizeof s_uuid);
    memset(s_elf, 0, sizeof s_elf);
    memset(s_translator, 0, sizeof s_translator);
    s_data_bytes = s_data_mtime = 0;
    snprintf(s_mode_name, sizeof s_mode_name, "unloaded");
    prep_unlock();
}

void rsx_prep_count_hit(void)
{
    if (!rsx_prep_enabled()) return;
    prep_lock();
    s_hits++;
    prep_unlock();
}

int rsx_drain_prof_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PS3RECOMP_DRAIN_PROF");
        on = (e && *e && *e != '0') ? 1 : 0;
    }
    return on;
}

static uint64_t s_dprof_us[RSX_DPROF_N];
static unsigned s_dprof_frames;

void rsx_drain_prof_add(int bucket, uint64_t us)
{
    if (!rsx_drain_prof_on() || bucket < 0 || bucket >= RSX_DPROF_N) return;
    s_dprof_us[bucket] += us;
}

void rsx_drain_prof_frame(void)
{
    if (!rsx_drain_prof_on()) return;
    if ((++s_dprof_frames % 60u) != 0u) return;
    fprintf(stderr,
            "[drain-prof] frames=60 drain_ms=%.2f texhash_ms=%.2f texup_ms=%.2f draw_ms=%.2f desc_ms=%.2f alloc_ms=%.2f lookup_ms=%.2f copy_ms=%.2f rp_ms=%.2f cmd_ms=%.2f submit_ms=%.2f wait_ms=%.2f present_ms=%.2f\n",
            s_dprof_us[RSX_DPROF_DRAIN] / 60000.0,
            s_dprof_us[RSX_DPROF_TEXHASH] / 60000.0,
            s_dprof_us[RSX_DPROF_TEXUP] / 60000.0,
            s_dprof_us[RSX_DPROF_DRAW] / 60000.0,
            s_dprof_us[RSX_DPROF_DESC] / 60000.0,
            s_dprof_us[RSX_DPROF_ALLOC] / 60000.0,
            s_dprof_us[RSX_DPROF_LOOKUP] / 60000.0,
            s_dprof_us[RSX_DPROF_COPY] / 60000.0,
            s_dprof_us[RSX_DPROF_RP] / 60000.0,
            s_dprof_us[RSX_DPROF_CMD] / 60000.0,
            s_dprof_us[RSX_DPROF_SUBMIT] / 60000.0,
            s_dprof_us[RSX_DPROF_WAIT] / 60000.0,
            s_dprof_us[RSX_DPROF_PRESENT] / 60000.0);
    memset(s_dprof_us, 0, sizeof s_dprof_us);
}
