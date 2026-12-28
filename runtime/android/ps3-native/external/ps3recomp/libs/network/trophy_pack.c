/* Parse the original PS3 TROPHY.TRP container used by Sonic 4 Episode I.
 * Layout measured from NPWR00954_00/TROPHY.TRP:
 *   magic 0xDCA24D00, version 1, file_size, file_count, element_size 64
 *   each entry: name[32], offset u64, size u64, flag u32, pad
 * SFM files in this title are plaintext XML with a signature comment. */

#include "trophy_pack.h"
#include "sceNpTrophy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <ctype.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <ctype.h>
#endif

#include "../codec/stb_image.h"

static uint32_t be32(const unsigned char* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint64_t be64(const unsigned char* p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static int grade_from_ttype(char t)
{
    switch (t) {
    case 'P': case 'p': return SCE_NP_TROPHY_GRADE_PLATINUM;
    case 'G': case 'g': return SCE_NP_TROPHY_GRADE_GOLD;
    case 'S': case 's': return SCE_NP_TROPHY_GRADE_SILVER;
    case 'B': case 'b': return SCE_NP_TROPHY_GRADE_BRONZE;
    default: return SCE_NP_TROPHY_GRADE_UNKNOWN;
    }
}

static const char* lang_file(const char* lang)
{
    if (!lang || !lang[0]) return "TROP.SFM";
    if (!strncmp(lang, "ja", 2)) return "TROP_00.SFM";
    if (!strncmp(lang, "en", 2)) return "TROP_01.SFM";
    if (!strncmp(lang, "fr", 2)) return "TROP_02.SFM";
    if (!strncmp(lang, "es", 2)) return "TROP_03.SFM";
    if (!strncmp(lang, "de", 2)) return "TROP_04.SFM";
    if (!strncmp(lang, "it", 2)) return "TROP_05.SFM";
    return "TROP.SFM";
}

static void decode_xml_entities(char* s)
{
    char* r = s;
    char* w = s;
    while (*r) {
        if (*r == '&') {
            if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; continue; }
            if (!strncmp(r, "&lt;", 4)) { *w++ = '<'; r += 4; continue; }
            if (!strncmp(r, "&gt;", 4)) { *w++ = '>'; r += 4; continue; }
            if (!strncmp(r, "&quot;", 6)) { *w++ = '"'; r += 6; continue; }
            if (!strncmp(r, "&apos;", 6)) { *w++ = '\''; r += 6; continue; }
            if (r[1] == '#') {
                char* end = NULL;
                unsigned long cp = (r[2] == 'x' || r[2] == 'X')
                    ? strtoul(r + 3, &end, 16)
                    : strtoul(r + 2, &end, 10);
                if (end && *end == ';' && cp > 0 && cp <= 0x10FFFF) {
                    if (cp < 0x80) {
                        *w++ = (char)cp;
                    } else if (cp < 0x800) {
                        *w++ = (char)(0xC0 | (cp >> 6));
                        *w++ = (char)(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        *w++ = (char)(0xE0 | (cp >> 12));
                        *w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
                        *w++ = (char)(0x80 | (cp & 0x3F));
                    } else {
                        *w++ = (char)(0xF0 | (cp >> 18));
                        *w++ = (char)(0x80 | ((cp >> 12) & 0x3F));
                        *w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
                        *w++ = (char)(0x80 | (cp & 0x3F));
                    }
                    r = end + 1;
                    continue;
                }
            }
        }
        *w++ = *r++;
    }
    *w = 0;
}

static void copy_tag(const char* xml, const char* tag, char* out, size_t cap)
{
    char open[64], close[64];
    const char *a, *b;
    size_t n;
    if (!out || cap == 0) return;
    out[0] = 0;
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close, sizeof close, "</%s>", tag);
    a = strstr(xml, open);
    if (!a) return;
    a += strlen(open);
    b = strstr(a, close);
    if (!b || b < a) return;
    n = (size_t)(b - a);
    if (n >= cap) n = cap - 1;
    memcpy(out, a, n);
    out[n] = 0;
    decode_xml_entities(out);
    n = strlen(out);
    while (n && (out[n - 1] == ' ' || out[n - 1] == '\n' || out[n - 1] == '\r'))
        out[--n] = 0;
}

static int attr_int(const char* tag, const char* key, int fallback)
{
    char pat[32];
    const char* p;
    snprintf(pat, sizeof pat, "%s=\"", key);
    p = strstr(tag, pat);
    if (!p) return fallback;
    return atoi(p + strlen(pat));
}

static int attr_hidden(const char* tag)
{
    return strstr(tag, "hidden=\"yes\"") != NULL;
}

static char attr_ttype(const char* tag)
{
    const char* p = strstr(tag, "ttype=\"");
    return p ? p[7] : 'B';
}

static unsigned char* find_named(unsigned char* base, uint32_t count, const char* name,
                                 uint32_t* size_out)
{
    uint32_t i;
    for (i = 0; i < count; i++) {
        const unsigned char* e = base + 64 + i * 64;
        char entry[33];
        memcpy(entry, e, 32);
        entry[32] = 0;
        if (strcmp(entry, name) == 0) {
            uint64_t off = be64(e + 32);
            uint64_t sz = be64(e + 40);
            if (size_out) *size_out = (uint32_t)sz;
            return base + off; /* caller checks bounds separately */
            (void)sz;
        }
    }
    return NULL;
}

static int entry_bounds(const unsigned char* file, size_t file_size, const unsigned char* entry,
                        const unsigned char** ptr, uint32_t* size)
{
    uint64_t off = be64(entry + 32);
    uint64_t sz = be64(entry + 40);
    if (off > file_size || sz > file_size || off + sz > file_size) return 0;
    *ptr = file + off;
    *size = (uint32_t)sz;
    return 1;
}

static const unsigned char* find_entry(const unsigned char* file, uint32_t count, const char* name)
{
    uint32_t i;
    for (i = 0; i < count; i++) {
        const unsigned char* e = file + 64 + i * 64;
        char entry[33];
        memcpy(entry, e, 32);
        entry[32] = 0;
        if (strcmp(entry, name) == 0) return e;
    }
    return NULL;
}

static void parse_sfm(const char* xml, TrophyPack* pack, int english)
{
    const char* p = xml;
    copy_tag(xml, "title-name", pack->title, sizeof pack->title);
    copy_tag(xml, "title-detail", pack->description, sizeof pack->description);
    copy_tag(xml, "npcommid", pack->comm_id, sizeof pack->comm_id);
    copy_tag(xml, "trophyset-version", pack->set_version, sizeof pack->set_version);

    while ((p = strstr(p, "<trophy ")) != NULL) {
        const char* end = strchr(p, '>');
        char tag[256];
        int id, idx;
        size_t n;
        if (!end) break;
        n = (size_t)(end - p);
        if (n >= sizeof tag) n = sizeof tag - 1;
        memcpy(tag, p, n);
        tag[n] = 0;
        id = attr_int(tag, "id", -1);
        if (id < 0 || id >= TROPHY_PACK_MAX) {
            p = end + 1;
            continue;
        }
        idx = id;
        pack->trophies[idx].id = id;
        pack->trophies[idx].grade = grade_from_ttype(attr_ttype(tag));
        pack->trophies[idx].hidden = attr_hidden(tag);
        pack->trophies[idx].pid = attr_int(tag, "pid", -1);
        if (id + 1 > pack->count) pack->count = id + 1;

        if (end[0] == '>' && end[1] != '/') {
            const char* close = strstr(end, "</trophy>");
            if (close) {
                char block[1024];
                size_t bn = (size_t)(close - (end + 1));
                if (bn >= sizeof block) bn = sizeof block - 1;
                memcpy(block, end + 1, bn);
                block[bn] = 0;
                if (english) {
                    copy_tag(block, "name", pack->trophies[idx].name_en, TROPHY_PACK_NAME);
                    copy_tag(block, "detail", pack->trophies[idx].detail_en, TROPHY_PACK_DETAIL);
                } else {
                    copy_tag(block, "name", pack->trophies[idx].name, TROPHY_PACK_NAME);
                    copy_tag(block, "detail", pack->trophies[idx].detail, TROPHY_PACK_DETAIL);
                }
            }
        }
        p = end + 1;
    }
}

static void decode_icon(TrophyPackEntry* t, const unsigned char* png, uint32_t size)
{
    int w = 0, h = 0, comp = 0;
    unsigned char* rgba;
    if (!png || size < 8) return;
    rgba = stbi_load_from_memory(png, (int)size, &w, &h, &comp, 4);
    if (!rgba) return;
    t->icon_rgba = rgba;
    t->icon_w = w;
    t->icon_h = h;
}

void trophy_pack_free(TrophyPack* pack)
{
    int i;
    if (!pack) return;
    for (i = 0; i < TROPHY_PACK_MAX; i++) {
        free(pack->trophies[i].icon_rgba);
        pack->trophies[i].icon_rgba = NULL;
    }
    memset(pack, 0, sizeof *pack);
}

const TrophyPackEntry* trophy_pack_find(const TrophyPack* pack, int id)
{
    if (!pack || !pack->loaded || id < 0 || id >= pack->count) return NULL;
    if (pack->trophies[id].name[0] == 0 && pack->trophies[id].name_en[0] == 0) return NULL;
    return &pack->trophies[id];
}

void trophy_pack_load_supplementary(const char* path, TrophyPack* out, const char* req_lang);

int trophy_pack_load_trp(const char* trp_path, const char* lang, TrophyPack* out)
{
    FILE* fp;
    long sz;
    unsigned char* file;
    uint32_t magic, version, count, elem;
    uint64_t declared;
    const unsigned char *conf_e, *sfm_e, *en_e;
    const unsigned char *conf = NULL, *sfm = NULL, *en = NULL;
    uint32_t conf_sz = 0, sfm_sz = 0, en_sz = 0;
    char* conf_xml;
    char* sfm_xml;
    char* en_xml;
    int i;

    if (!trp_path || !out) return 0;
    trophy_pack_free(out);

    fp = fopen(trp_path, "rb");
    if (!fp) return 0;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return 0; }
    sz = ftell(fp);
    if (sz < 128) { fclose(fp); return 0; }
    rewind(fp);
    file = (unsigned char*)malloc((size_t)sz);
    if (!file) { fclose(fp); return 0; }
    if (fread(file, 1, (size_t)sz, fp) != (size_t)sz) {
        free(file);
        fclose(fp);
        return 0;
    }
    fclose(fp);

    magic = be32(file);
    version = be32(file + 4);
    declared = be64(file + 8);
    count = be32(file + 16);
    elem = be32(file + 20);
    if (magic != 0xDCA24D00u || version != 1 || elem != 64 || count == 0 || count > 256 ||
        declared != (uint64_t)sz || 64ull + (uint64_t)count * 64ull > (uint64_t)sz) {
        free(file);
        return 0;
    }

    conf_e = find_entry(file, count, "TROPCONF.SFM");
    en_e = find_entry(file, count, "TROP.SFM");
    if (!en_e) en_e = find_entry(file, count, "TROP_01.SFM");
    sfm_e = find_entry(file, count, lang_file(lang));
    if (!sfm_e) sfm_e = en_e;
    if (!conf_e || !sfm_e || !entry_bounds(file, (size_t)sz, conf_e, &conf, &conf_sz) ||
        !entry_bounds(file, (size_t)sz, sfm_e, &sfm, &sfm_sz)) {
        free(file);
        return 0;
    }
    if (en_e) entry_bounds(file, (size_t)sz, en_e, &en, &en_sz);

    conf_xml = (char*)malloc(conf_sz + 1);
    sfm_xml = (char*)malloc(sfm_sz + 1);
    en_xml = en ? (char*)malloc(en_sz + 1) : NULL;
    if (!conf_xml || !sfm_xml || (en && !en_xml)) {
        free(conf_xml); free(sfm_xml); free(en_xml); free(file);
        return 0;
    }
    memcpy(conf_xml, conf, conf_sz); conf_xml[conf_sz] = 0;
    memcpy(sfm_xml, sfm, sfm_sz); sfm_xml[sfm_sz] = 0;
    if (en_xml) { memcpy(en_xml, en, en_sz); en_xml[en_sz] = 0; }

    parse_sfm(conf_xml, out, 0);
    parse_sfm(sfm_xml, out, 0);
    if (en_xml) parse_sfm(en_xml, out, 1);

    for (i = 0; i < out->count; i++) {
        char png_name[16];
        const unsigned char* png_e;
        const unsigned char* png = NULL;
        uint32_t png_sz = 0;
        TrophyPackEntry* t = &out->trophies[i];
        if (!t->name[0] && t->name_en[0])
            memcpy(t->name, t->name_en, TROPHY_PACK_NAME);
        if (!t->detail[0] && t->detail_en[0])
            memcpy(t->detail, t->detail_en, TROPHY_PACK_DETAIL);
        if (!t->name_en[0] && t->name[0])
            memcpy(t->name_en, t->name, TROPHY_PACK_NAME);
        switch (t->grade) {
        case SCE_NP_TROPHY_GRADE_PLATINUM: out->platinum++; break;
        case SCE_NP_TROPHY_GRADE_GOLD: out->gold++; break;
        case SCE_NP_TROPHY_GRADE_SILVER: out->silver++; break;
        case SCE_NP_TROPHY_GRADE_BRONZE: out->bronze++; break;
        default: break;
        }
        snprintf(png_name, sizeof png_name, "TROP%03d.PNG", t->id);
        png_e = find_entry(file, count, png_name);
        if (png_e && entry_bounds(file, (size_t)sz, png_e, &png, &png_sz))
            decode_icon(t, png, png_sz);
    }

    /* The supplement loader refuses a pack that is not loaded yet, so this has
     * to be set before it runs. */
    out->loaded = out->count > 0;

    /* Apply supplementary translations for languages not in the original TRP.
     * The launcher sets SONIC4_TROPHY_SUPPLEMENTARY to a JSON file path.
     * A language with its own SFM keeps the original text. */
    if (lang && lang[0] && strcmp(lang_file(lang), "TROP.SFM") == 0) {
        const char* sup_path = getenv("SONIC4_TROPHY_SUPPLEMENTARY");
        if (sup_path && sup_path[0])
            trophy_pack_load_supplementary(sup_path, out, lang);
    }

    free(conf_xml);
    free(sfm_xml);
    free(en_xml);
    free(file);
    (void)find_named;
    return out->loaded;
}

static int file_exists(const char* path)
{
    FILE* fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

int trophy_pack_find_trp(char* out, size_t out_size)
{
    const char* vfs = getenv("PS3_VFS_ROOT");
    const char* forced = getenv("SONIC4_TROPHY_TRP");
    char cand[1024];
    if (forced && forced[0] && file_exists(forced)) {
        snprintf(out, out_size, "%s", forced);
        return 1;
    }
    if (vfs && vfs[0]) {
        snprintf(cand, sizeof cand, "%s/PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP", vfs);
        if (file_exists(cand)) {
            snprintf(out, out_size, "%s", cand);
            return 1;
        }
        snprintf(cand, sizeof cand, "%s/TROPDIR/NPWR00954_00/TROPHY.TRP", vfs);
        if (file_exists(cand)) {
            snprintf(out, out_size, "%s", cand);
            return 1;
        }
    }
#ifdef _WIN32
    {
        WIN32_FIND_DATAA fd;
        HANDLE h;
        const char* roots[2];
        int r;
        roots[0] = vfs;
        roots[1] = ".";
        for (r = 0; r < 2; r++) {
            char pattern[1024];
            if (!roots[r] || !roots[r][0]) continue;
            snprintf(pattern, sizeof pattern, "%s/PS3_GAME/TROPDIR/*/TROPHY.TRP", roots[r]);
            h = FindFirstFileA(pattern, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                snprintf(out, out_size, "%s/PS3_GAME/TROPDIR/%s/TROPHY.TRP", roots[r], fd.cFileName);
                /* FindFirstFile on TROPHY.TRP returns the file; rebuild from parent. */
                FindClose(h);
                snprintf(pattern, sizeof pattern, "%s/PS3_GAME/TROPDIR/*", roots[r]);
                h = FindFirstFileA(pattern, &fd);
                if (h != INVALID_HANDLE_VALUE) {
                    do {
                        if (fd.cFileName[0] == '.') continue;
                        snprintf(cand, sizeof cand, "%s/PS3_GAME/TROPDIR/%s/TROPHY.TRP",
                                 roots[r], fd.cFileName);
                        if (file_exists(cand)) {
                            snprintf(out, out_size, "%s", cand);
                            FindClose(h);
                            return 1;
                        }
                    } while (FindNextFileA(h, &fd));
                    FindClose(h);
                }
            }
        }
    }
#else
    {
        const char* roots[2];
        int r;
        roots[0] = vfs;
        roots[1] = ".";
        for (r = 0; r < 2; r++) {
            char dir[1024];
            DIR* d;
            struct dirent* ent;
            if (!roots[r] || !roots[r][0]) continue;
            snprintf(dir, sizeof dir, "%s/PS3_GAME/TROPDIR", roots[r]);
            d = opendir(dir);
            if (!d) continue;
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') continue;
                if (snprintf(cand, sizeof cand, "%s/%s/TROPHY.TRP", dir, ent->d_name) >= (int)sizeof cand)
                    continue;
                if (file_exists(cand)) {
                    snprintf(out, out_size, "%s", cand);
                    closedir(d);
                    return 1;
                }
            }
            closedir(d);
        }
    }
#endif
    return 0;
}

/* ---- Supplementary Portuguese translations (outside the original TRP) ---- */

static void sup_copy(char* dst, size_t cap, const char* src)
{
    size_t len = strlen(src);
    if (len >= cap) {
        len = cap - 1;
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) len--;
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

/* Minimal JSON helpers — avoids pulling in a full JSON library. */
static int jskip(const char* p, int* i)
{
    while (p[*i] == ' ' || p[*i] == '\t' || p[*i] == '\n' || p[*i] == '\r') (*i)++;
    return p[*i];
}

static int jparse_str(const char* p, int* i, char* out, size_t cap)
{
    int si = 0;
    if (p[*i] != '"') return 0;
    (*i)++;
    /* The largest escape writes three bytes. Text past the capacity is dropped
     * but still consumed, so the caller resumes after the closing quote. */
    while (p[*i] && p[*i] != '"') {
        if (si + 3 >= (int)cap) {
            if (p[*i] == '\\' && p[*i + 1]) (*i)++;
            (*i)++;
            continue;
        }
        if (p[*i] == '\\') {
            (*i)++;
            if (!p[*i]) break;
            switch (p[*i]) {
            case '"': case '\\': case '/': out[si++] = p[*i]; break;
            case 'b': out[si++] = '\b'; break;
            case 'f': out[si++] = '\f'; break;
            case 'n': out[si++] = '\n'; break;
            case 'r': out[si++] = '\r'; break;
            case 't': out[si++] = '\t'; break;
            case 'u':
                if (isxdigit((unsigned char)p[*i + 1]) && isxdigit((unsigned char)p[*i + 2])
                    && isxdigit((unsigned char)p[*i + 3]) && isxdigit((unsigned char)p[*i + 4])) {
                    int cp = 0;
                    for (int d = 1; d <= 4; d++) {
                        char h = p[*i + d];
                        cp = cp * 16 + (h >= '0' && h <= '9' ? h - '0'
                            : h >= 'a' && h <= 'f' ? h - 'a' + 10
                            : h - 'A' + 10);
                    }
                    if (cp < 0x80) { out[si++] = (char)cp; }
                    else if (cp < 0x800) { out[si++] = (char)(0xC0 | (cp >> 6)); out[si++] = (char)(0x80 | (cp & 0x3F)); }
                    else { out[si++] = (char)(0xE0 | (cp >> 12)); out[si++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[si++] = (char)(0x80 | (cp & 0x3F)); }
                    *i += 4;
                } else { out[si++] = p[*i]; }
                break;
            default: out[si++] = p[*i]; break;
            }
        } else {
            out[si++] = p[*i];
        }
        (*i)++;
    }
    if (p[*i] == '"') (*i)++;
    out[si] = 0;
    return 1;
}

static int jparse_int(const char* p, int* i)
{
    int v = 0;
    int neg = 0;
    if (p[*i] == '-') { neg = 1; (*i)++; }
    while (p[*i] >= '0' && p[*i] <= '9') { v = v * 10 + (p[*i] - '0'); (*i)++; }
    return neg ? -v : v;
}

static int jmatch(const char* p, int* i, const char* key)
{
    int ki = 0;
    jskip(p, i);
    while (p[*i] && key[ki]) {
        if (p[*i] != key[ki]) return 0;
        (*i)++; ki++;
    }
    return key[ki] == 0;
}

void trophy_pack_load_supplementary(const char* path, TrophyPack* out, const char* req_lang)
{
    FILE* fp;
    long sz;
    char* buf;
    TrophyPackEntry* before;
    int complete = 0;
    int i;
    if (!path || !path[0] || !out || !out->loaded) return;

    fp = fopen(path, "rb");
    if (!fp) return;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return; }
    sz = ftell(fp);
    if (sz < 10 || sz > 65536) { fclose(fp); return; }
    rewind(fp);
    buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return; }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { free(buf); fclose(fp); return; }
    fclose(fp);
    buf[sz] = 0;

    /* Quick check: this supplement replaces English text. Only apply when
     * the TRP actually fell back to English for this language. */
    if (req_lang && req_lang[0] && strncmp(req_lang, "en", 2) != 0) {
        i = 0; jskip(buf, &i);
        if (buf[i] == '{') {
            i++; jskip(buf, &i);
            if (jmatch(buf, &i, "\"source_lang\"")) {
                jskip(buf, &i);
                char sl[8] = {0};
                if (buf[i] == '"') {
                    i++; int s = 0;
                    while (buf[i] && buf[i] != '"' && s < 7) sl[s++] = buf[i++];
                    if (strncmp(sl, "en", 2) != 0) { free(buf); return; }
                }
            }
        }
    }

    /* Walk the top-level object for "trophies" array. */
    i = 0; jskip(buf, &i);
    if (buf[i] != '{') { free(buf); return; }
    i++; jskip(buf, &i);

    while (buf[i]) {
        char key[32] = {0};
        jskip(buf, &i);
        if (buf[i] != '"') break;
        {
            int k = 0;
            i++;
            while (buf[i] && buf[i] != '"' && k < 31) key[k++] = buf[i++];
        }
        if (buf[i] == '"') i++;
        jskip(buf, &i);
        if (buf[i] != ':') { free(buf); return; }
        i++;

        if (strcmp(key, "trophies") == 0) {
            jskip(buf, &i);
            if (buf[i] != '[') { free(buf); return; }
            i++;
            before = (TrophyPackEntry*)malloc(sizeof out->trophies);
            if (!before) { free(buf); return; }
            memcpy(before, out->trophies, sizeof out->trophies);
            while (buf[i]) {
                jskip(buf, &i);
                if (buf[i] != '{') break;
                /* Parse one trophy entry: { "id":N, "name":"...", "detail":"..." } */
                {
                    int t_id = -1;
                    char t_name[TROPHY_PACK_NAME] = {0};
                    char t_detail[TROPHY_PACK_DETAIL] = {0};
                    int ti = i + 1;
                    while (buf[ti]) {
                        jskip(buf, &ti);
                        if (buf[ti] != '"') break;
                        char tk[16] = {0};
                        {
                            int k = 0; ti++;
                            while (buf[ti] && buf[ti] != '"' && k < 15) tk[k++] = buf[ti++];
                        }
                        if (buf[ti] == '"') ti++;
                        jskip(buf, &ti);
                        if (buf[ti] != ':') break;
                        ti++;
                        jskip(buf, &ti);
                        if (strcmp(tk, "id") == 0 && buf[ti] == '"') {
                            /* skip string id if present */
                            ti++;
                            while (buf[ti] && buf[ti] != '"') ti++;
                            if (buf[ti] == '"') ti++;
                        } else if (strcmp(tk, "id") == 0) {
                            t_id = jparse_int(buf, &ti);
                        } else if (strcmp(tk, "name") == 0) {
                            jparse_str(buf, &ti, t_name, sizeof t_name);
                        } else if (strcmp(tk, "detail") == 0) {
                            jparse_str(buf, &ti, t_detail, sizeof t_detail);
                        } else {
                            /* skip value */
                            if (buf[ti] == '"') {
                                ti++;
                                while (buf[ti] && buf[ti] != '"') { if (buf[ti] == '\\') ti++; ti++; }
                                if (buf[ti] == '"') ti++;
                            } else if (buf[ti] == '{' || buf[ti] == '[') {
                                int depth = 1; ti++;
                                while (buf[ti] && depth > 0) {
                                    if (buf[ti] == '{' || buf[ti] == '[') depth++;
                                    else if (buf[ti] == '}' || buf[ti] == ']') depth--;
                                    ti++;
                                }
                            } else {
                                while (buf[ti] && buf[ti] != ',' && buf[ti] != '}') ti++;
                            }
                        }
                        jskip(buf, &ti);
                        if (buf[ti] == '}') { ti++; break; }
                        if (buf[ti] == ',') ti++;
                    }
                    i = ti;
                    /* Apply to matching trophy */
                    if (t_id >= 0 && t_id < out->count) {
                        TrophyPackEntry* t = &out->trophies[t_id];
                        if (t_name[0]) sup_copy(t->name, sizeof t->name, t_name);
                        if (t_detail[0]) sup_copy(t->detail, sizeof t->detail, t_detail);
                    }
                }
                jskip(buf, &i);
                if (buf[i] == ']') { i++; complete = 1; break; }
                if (buf[i] == ',') i++;
            }
            /* A truncated or malformed list would mix two languages in one
             * set. Keep the original text for all of it instead. */
            if (!complete) {
                memcpy(out->trophies, before, sizeof out->trophies);
                printf("[sceNpTrophy] Ignoring malformed supplement %s\n", path);
            }
            free(before);
            break;
        } else {
            /* Skip non-trophies value */
            jskip(buf, &i);
            if (buf[i] == '"') {
                i++;
                while (buf[i] && buf[i] != '"') { if (buf[i] == '\\') i++; i++; }
                if (buf[i] == '"') i++;
            } else if (buf[i] == '{') {
                int depth = 1; i++;
                while (buf[i] && depth > 0) {
                    if (buf[i] == '{') depth++;
                    else if (buf[i] == '}') depth--;
                    i++;
                }
            } else if (buf[i] == '[') {
                int depth = 1; i++;
                while (buf[i] && depth > 0) {
                    if (buf[i] == '[') depth++;
                    else if (buf[i] == ']') depth--;
                    i++;
                }
            } else {
                while (buf[i] && buf[i] != ',' && buf[i] != '}') i++;
            }
            jskip(buf, &i);
            if (buf[i] == '}') { free(buf); return; }
            if (buf[i] == ',') i++;
        }
    }

    free(buf);
}
