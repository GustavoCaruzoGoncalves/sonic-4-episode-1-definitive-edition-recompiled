/*
 * ps3recomp - HLSL -> SPIR-V -> GLSL, through glslang and spirv-cross
 *
 * See rsx_shader_glsl.h for why this exists and what it promises about
 * bindings. This is a straight walk through the two libraries; the choices
 * worth knowing about are:
 *
 *   - glslang is driven through its C++ API, not its C one. HLSL has no fixed
 *     entry point name, so glslang has to be told which function is the entry
 *     point or the link step reports "Entry point not found" -- and the C API
 *     only grew a setter for that in glslang 16, while Ubuntu 24.04 packages
 *     15.1. TShader::setEntryPoint has always been there.
 *   - Vulkan rules, SPIR-V 1.3. glslang's HLSL front end only targets Vulkan
 *     semantics, and 1.3 is the floor spirv-cross accepts for everything the
 *     decompilers emit.
 *   - Auto-mapped bindings and locations, then TProgram::mapIO. The HLSL
 *     carries register() numbers for every resource, which glslang keeps as
 *     SPIR-V bindings; mapIO is what numbers the varyings and the vertex
 *     attributes in declaration order.
 *   - The SPIR-V is legalized (glslang's HLSL front end asks for it; the
 *     optimizer is on for exactly that pass) before spirv-cross sees it.
 *   - spirv-cross honours the SPIR-V bindings as the GLSL slot numbers
 *     (GLSL_ENABLE_DECORATION_BINDING). Without it spirv-cross would allocate
 *     buffer/texture/sampler indices itself, in an order the backend could
 *     not predict. Only options that exist in the spirv-cross Debian and
 *     Ubuntu package are used.
 */
#include "rsx_shader_glsl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(PS3RECOMP_HAVE_GLSL_TRANSLATION)

#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <spirv_cross_c.h>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

/* 450 on a GL 4.5 context. A GL 4.3 context (Intel HD Graphics 5500) rejects
 * #version 450 outright, so every guest pipeline fails and the window stays
 * the clear colour. The backend sets this from GL_SHADING_LANGUAGE_VERSION. */
static unsigned g_glsl_version = 450u;

namespace {

void put_log(char* log, u32 log_size, const char* what, const char* detail)
{
    if (!log || log_size == 0) return;
    snprintf(log, log_size, "%s%s%s", what ? what : "",
             (what && detail && *detail) ? ": " : "", detail ? detail : "");
}

bool glslang_ready()
{
    static bool inited = false;
    if (!inited) {
        if (!glslang::InitializeProcess()) return false;
        inited = true;
    }
    return true;
}

/* HLSL -> SPIR-V. Returns false with the reason in `log`. */
bool hlsl_to_spirv(const char* hlsl, EShLanguage lang, std::vector<unsigned int>& spirv,
                   char* log, u32 log_size)
{
    const EShMessages msgs = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl);

    glslang::TShader shader(lang);
    const char* strings[1] = { hlsl };
    shader.setStrings(strings, 1);
    shader.setEnvInput(glslang::EShSourceHlsl, lang, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
    /* SPIR-V FragCoord.w is 1/w (FXC's SV_POSITION.w is w): tells the FP
     * decompiler's _rsx_inv_w helper which one it gets. */
    shader.setPreamble("#define RSX_FRAGCOORD_W_IS_RCP 1\n"
                       /* OpenGL-only vertex point size: the decompilers' VSOutput
                        * gains a PointSize built-in and VPConst a vp_pointsize
                        * row behind this macro (rsx_vp_decompiler.h). */
                       "#define RSX_POINT_SIZE_BUILTIN 1\n");
    shader.setEntryPoint("main");
    shader.setAutoMapBindings(true);
    shader.setAutoMapLocations(true);
    if (!shader.parse(GetDefaultResources(), 100, false, msgs)) {
        put_log(log, log_size, "HLSL parse", shader.getInfoLog());
        return false;
    }

    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(msgs)) {
        put_log(log, log_size, "HLSL link", program.getInfoLog());
        return false;
    }
    if (!program.mapIO()) {
        put_log(log, log_size, "HLSL io map", program.getInfoLog());
        return false;
    }

    spv::SpvBuildLogger logger;
    glslang::SpvOptions opts;
    opts.disableOptimizer = false;     /* run the HLSL legalization passes */
    glslang::GlslangToSpv(*program.getIntermediate(lang), spirv, &logger, &opts);
    if (spirv.empty()) {
        put_log(log, log_size, "SPIR-V generation", logger.getAllMessages().c_str());
        return false;
    }
    return true;
}

/* PS3RECOMP_GLSL_FAST=1: keep spirv-cross's fast:: math (see spirv_to_glsl). */
bool glsl_keep_fast()
{
    static int keep_fast = -1;
    if (keep_fast < 0) keep_fast = getenv("PS3RECOMP_GLSL_FAST") ? 1 : 0;
    return keep_fast != 0;
}

/* PS3RECOMP_GLSL_INVARIANT=0: a vertex program's position is not marked
 * [[invariant]] (see spirv_to_glsl). */
bool glsl_invariant()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PS3RECOMP_GLSL_INVARIANT");
        on = !(e && *e && atoi(e) == 0);
    }
    return on != 0;
}

/* Expand rsx_tex[16]/rsx_samp[16] (and indexed uses) so spirv-cross can
 * build combined image samplers. Vulkan-semantics GLSL (texture2D+sampler)
 * is not accepted by desktop GL drivers without GL_KHR_vulkan_glsl. */
std::string expand_hlsl_for_glsl(const char* hlsl)
{
    std::string s(hlsl ? hlsl : "");
    const char* tex16 = "Texture2D    rsx_tex[16] : register(t0);\n";
    size_t at = s.find(tex16);
    if (at != std::string::npos) {
        std::string block;
        for (u32 i = 0; i < 16; i++) {
            char line[96];
            snprintf(line, sizeof line, "Texture2D rsx_tex%u : register(t%u);\n", i, i);
            block += line;
        }
        s.replace(at, strlen(tex16), block);
    }
    const char* samp16 = "SamplerState rsx_samp[16] : register(s0);\n";
    at = s.find(samp16);
    if (at != std::string::npos) {
        std::string block;
        for (u32 i = 0; i < 16; i++) {
            char line[96];
            snprintf(line, sizeof line, "SamplerState rsx_samp%u : register(s%u);\n", i, i);
            block += line;
        }
        s.replace(at, strlen(samp16), block);
    }
    for (int i = 15; i >= 0; i--) {
        char from[32], to[32];
        snprintf(from, sizeof from, "rsx_tex[%d]", i);
        snprintf(to, sizeof to, "rsx_tex%d", i);
        for (;;) {
            size_t p = s.find(from);
            if (p == std::string::npos) break;
            s.replace(p, strlen(from), to);
        }
        snprintf(from, sizeof from, "rsx_samp[%d]", i);
        snprintf(to, sizeof to, "rsx_samp%d", i);
        for (;;) {
            size_t p = s.find(from);
            if (p == std::string::npos) break;
            s.replace(p, strlen(from), to);
        }
    }
    return s;
}

/* SPIR-V -> desktop GLSL with combined samplers into `out`. */
bool spirv_to_glsl(const std::vector<unsigned int>& spirv, bool vertex, char* out, u32 out_size,
                  char* log, u32 log_size)
{
    (void)vertex;
    spvc_context ctx = nullptr;
    if (spvc_context_create(&ctx) != SPVC_SUCCESS || !ctx) {
        put_log(log, log_size, "spvc_context_create failed", nullptr);
        return false;
    }
    bool ok = false;
    spvc_parsed_ir ir = nullptr;
    spvc_compiler comp = nullptr;
    spvc_compiler_options opt = nullptr;
    const char* glsl = nullptr;

    if (spvc_context_parse_spirv(ctx, (const SpvId*)spirv.data(), spirv.size(), &ir) != SPVC_SUCCESS) {
        put_log(log, log_size, "SPIR-V parse", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    if (spvc_context_create_compiler(ctx, SPVC_BACKEND_GLSL, ir,
                                     SPVC_CAPTURE_MODE_TAKE_OWNERSHIP, &comp) != SPVC_SUCCESS) {
        put_log(log, log_size, "GLSL compiler", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    if (spvc_compiler_build_combined_image_samplers(comp) != SPVC_SUCCESS) {
        put_log(log, log_size, "combined samplers", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    {
        const spvc_combined_image_sampler* cis = nullptr;
        size_t n = 0;
        spvc_compiler_get_combined_image_samplers(comp, &cis, &n);
        for (size_t i = 0; i < n; i++) {
            const char* iname = spvc_compiler_get_name(comp, cis[i].image_id);
            if (iname && iname[0])
                spvc_compiler_set_name(comp, cis[i].combined_id, iname);
        }
    }
    if (spvc_compiler_create_compiler_options(comp, &opt) != SPVC_SUCCESS) {
        put_log(log, log_size, "GLSL options", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    /* GLSL 450 matches our GL 4.5 context: SSO + layout(binding=) are core,
     * avoiding ARB_separate_shader_objects quirks that produced empty link
     * logs on 330. Combined sampler2D after expanding HLSL tex/samp arrays.
     * SEPARATE_SHADER_OBJECTS still forces layout(location=) on varyings so
     * VS `_entryPointOutput_*` and FS `input_*` link despite different names. */
    {
    const unsigned glsl_ver = g_glsl_version >= 330u ? g_glsl_version : 450u;
    spvc_compiler_options_set_uint(opt, SPVC_COMPILER_OPTION_GLSL_VERSION, glsl_ver);
    spvc_compiler_options_set_bool(opt, SPVC_COMPILER_OPTION_GLSL_ES, SPVC_FALSE);
    spvc_compiler_options_set_bool(opt, SPVC_COMPILER_OPTION_GLSL_VULKAN_SEMANTICS, SPVC_FALSE);
    /* layout(binding) is core from 420. Below that the extension has to
     * carry it; 450/430 keep the extension off (it confused older linkers). */
    spvc_compiler_options_set_bool(opt, SPVC_COMPILER_OPTION_GLSL_ENABLE_420PACK_EXTENSION,
                                   glsl_ver < 420u ? SPVC_TRUE : SPVC_FALSE);
    spvc_compiler_options_set_bool(opt, SPVC_COMPILER_OPTION_GLSL_SEPARATE_SHADER_OBJECTS, SPVC_TRUE);
    /* Guest HLSL / Vulkan SPIR-V use clip Z in [0,1]; desktop GL defaults to
     * [-1,1]. Remap so depth tests match the Vulkan backend. */
    spvc_compiler_options_set_bool(opt, SPVC_COMPILER_OPTION_FIXUP_DEPTH_CONVENTION, SPVC_TRUE);
    if (spvc_compiler_install_compiler_options(comp, opt) != SPVC_SUCCESS) {
        put_log(log, log_size, "GLSL options install", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    if (spvc_compiler_compile(comp, &glsl) != SPVC_SUCCESS || !glsl) {
        put_log(log, log_size, "GLSL emit", spvc_context_get_last_error_string(ctx));
        goto done;
    }
    {
        std::string text(glsl);
        /* Mark gl_Position invariant when requested so EQUAL depth passes
         * match across programs (same problem Metal solved with [[invariant]]).
         * With SEPARATE_SHADER_OBJECTS, spirv-cross emits an out gl_PerVertex
         * block — a top-level `invariant gl_Position;` then conflicts, so
         * qualify the member inside the block instead. */
        if (vertex && glsl_invariant() &&
            text.find("invariant vec4 gl_Position") == std::string::npos &&
            text.find("invariant gl_Position") == std::string::npos) {
            const char* member = "vec4 gl_Position;";
            const size_t mem = text.find(member);
            if (mem != std::string::npos && text.find("out gl_PerVertex") != std::string::npos) {
                text.replace(mem, strlen(member), "invariant vec4 gl_Position;");
            } else if (text.find("gl_Position =") != std::string::npos) {
                const size_t nl = text.find('\n');
                if (nl != std::string::npos)
                    text.insert(nl + 1, "invariant gl_Position;\n");
            }
        }
        (void)glsl_keep_fast(); /* reserved; GLSL path has no fast:: spelling */
        if (text.size() + 1 > out_size) {
            put_log(log, log_size, "GLSL output buffer too small", nullptr);
            goto done;
        }
        memcpy(out, text.c_str(), text.size() + 1);
    }
    ok = true;
    }
done:
    spvc_context_destroy(ctx);
    return ok;
}

/* ---- translation cache -------------------------------------------------
 * The translation is most of what a guest pipeline's first use costs on
 * OpenGL: in inFAMOUS 2 it was 83% of the 2.1 s that 218 first uses took
 * over two minutes of play, with single frames of up to 366 ms, against ~16%
 * for newLibraryWithSource and under 1% for the pipeline state (OpenGL keeps
 * its own cache of those). So the GLSL text is kept, in memory and, with
 * PS3RECOMP_GLSL_CACHE=<dir>, on disk across runs, as rsx_shader_spirv.cpp
 * keeps SPIR-V. A file stands for one stage + HLSL text + PS3RECOMP_GLSL_FAST
 * setting, and its header names the glslang and spirv-cross versions and
 * this file's build: a file written by any other combination is a miss. */
const u32 kCacheFormat = 8;            /* v8: GLSL version follows the GL context */
const u32 kCacheMagic = 0x4C534752u;   /* "RGLSL" */
/* The translator's identity: what it was built from stands for the front-end
 * and spirv-cross options above and the binding contract in rsx_shader_glsl.h.
 * The build passes a hash of those two files (CMakeLists.txt), so the files an
 * older translator wrote become misses and a plain rebuild keeps them; without
 * it, this file's compile time stands in, which retires them on every rebuild. */
#ifdef PS3RECOMP_GLSL_TRANSLATOR_ID
const char kTranslatorBuild[24] = PS3RECOMP_GLSL_TRANSLATOR_ID;
#else
const char kTranslatorBuild[24] = __DATE__ " " __TIME__;
#endif

struct Cache {
    std::mutex lock;
    std::unordered_map<std::string, std::string> map;
    std::string dir;
    bool dir_read = false;
    RsxGlslCacheStats stats = {};
};

Cache& cache()
{
    static Cache c;
    return c;
}

const std::string& cache_dir(Cache& c)
{
    if (!c.dir_read) {
        const char* e = getenv("PS3RECOMP_GLSL_CACHE");
        c.dir = (e && *e) ? e : "";
        c.dir_read = true;
    }
    return c.dir;
}

/* The stage, then every switch that changes the generated GLSL, then the HLSL
 * text. A switch missing here serves one setting's output under another, and
 * PS3RECOMP_GLSL_CACHE outlives the process, so it would survive a restart. */
std::string cache_key(const char* hlsl, int stage)
{
    std::string key(1, (char)('0' + stage));
    key += glsl_keep_fast() ? 'f' : 'p';
    key += glsl_invariant() ? 'i' : 'n';
    char ver[8];
    snprintf(ver, sizeof ver, "%u", g_glsl_version);
    key += ver;
    key += hlsl;
    return key;
}

std::string cache_path(const std::string& dir, const std::string& key)
{
    unsigned long long h = 0xcbf29ce484222325ull;       /* FNV-1a 64 */
    for (unsigned char ch : key) { h ^= ch; h *= 0x100000001b3ull; }
    char name[40];
    snprintf(name, sizeof name, "/%016llx.glsl", h);
    return dir + name;
}

/* Header: magic, format, glslang major/minor/patch, spirv-cross C API
 * major/minor/patch, translator build (six words), key bytes, GLSL bytes;
 * then the key and the GLSL. */
const int kHeaderWords = 16;

void cache_header(u32 hdr[kHeaderWords], const std::string& key, size_t msl_bytes)
{
    const glslang::Version v = glslang::GetVersion();
    unsigned sx_major = 0, sx_minor = 0, sx_patch = 0;
    spvc_get_version(&sx_major, &sx_minor, &sx_patch);
    hdr[0] = kCacheMagic; hdr[1] = kCacheFormat;
    hdr[2] = (u32)v.major; hdr[3] = (u32)v.minor; hdr[4] = (u32)v.patch;
    hdr[5] = sx_major; hdr[6] = sx_minor; hdr[7] = sx_patch;
    memcpy(&hdr[8], kTranslatorBuild, sizeof kTranslatorBuild);
    hdr[14] = (u32)key.size(); hdr[15] = (u32)msl_bytes;
}

bool cache_load(const std::string& path, const std::string& key, std::string& msl)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    u32 want[kHeaderWords], hdr[kHeaderWords];
    cache_header(want, key, 0);
    bool ok = fread(hdr, sizeof hdr, 1, f) == 1 &&
              memcmp(hdr, want, (kHeaderWords - 1) * sizeof(u32)) == 0 &&
              hdr[kHeaderWords - 1] != 0 && hdr[kHeaderWords - 1] <= (16u << 20);
    if (ok) {
        std::string stored(key.size(), '\0');
        ok = fread(&stored[0], 1, stored.size(), f) == stored.size() && stored == key;
    }
    if (ok) {
        msl.assign(hdr[kHeaderWords - 1], '\0');
        ok = fread(&msl[0], 1, msl.size(), f) == msl.size();
    }
    fclose(f);
    if (!ok) msl.clear();
    return ok;
}

/* Written under a temporary name and renamed, so a reader never sees half a file. */
void cache_store(const std::string& path, const std::string& key, const std::string& msl)
{
    char suffix[48];
    snprintf(suffix, sizeof suffix, ".%zx.tmp", std::hash<std::thread::id>{}(std::this_thread::get_id()));
    const std::string tmp = path + suffix;
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    u32 hdr[kHeaderWords];
    cache_header(hdr, key, msl.size());
    bool ok = fwrite(hdr, sizeof hdr, 1, f) == 1 &&
              fwrite(key.data(), 1, key.size(), f) == key.size() &&
              fwrite(msl.data(), 1, msl.size(), f) == msl.size();
    ok = (fclose(f) == 0) && ok;
#ifdef _WIN32
    if (ok) remove(path.c_str());      /* rename does not replace on Windows */
#endif
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) remove(tmp.c_str());
}

/* HLSL -> GLSL text, uncached. */
bool translate(const char* hlsl, int stage, std::string& msl, char* log, u32 log_size)
{
    if (!glslang_ready()) {
        put_log(log, log_size, "glslang::InitializeProcess failed", nullptr);
        return false;
    }
    const EShLanguage lang = (stage == RSX_SHADER_STAGE_VERTEX) ? EShLangVertex : EShLangFragment;
    const std::string expanded = expand_hlsl_for_glsl(hlsl);
    std::vector<unsigned int> spirv;
    if (!hlsl_to_spirv(expanded.c_str(), lang, spirv, log, log_size)) return false;
    std::vector<char> out(512u * 1024u);
    if (!spirv_to_glsl(spirv, stage == RSX_SHADER_STAGE_VERTEX, out.data(), (u32)out.size(), log, log_size)) return false;
    msl = out.data();
    return true;
}

} // namespace

extern "C" int rsx_hlsl_to_glsl_available(void) { return 1; }

extern "C" void rsx_hlsl_set_glsl_version(unsigned version)
{
    if (version < 330u) version = 330u;
    if (version > 460u) version = 460u;
    g_glsl_version = version;
}

extern "C" int rsx_hlsl_to_glsl(const char* hlsl, int stage,
                               char* out, u32 out_size,
                               char* log, u32 log_size)
{
    if (log && log_size) log[0] = '\0';
    if (!hlsl || !out || out_size == 0) {
        put_log(log, log_size, "bad arguments", nullptr);
        return -1;
    }
    out[0] = '\0';
    if (stage != RSX_SHADER_STAGE_VERTEX && stage != RSX_SHADER_STAGE_FRAGMENT) {
        put_log(log, log_size, "unknown shader stage", nullptr);
        return -1;
    }

    /* One lock around the whole lookup and translation: glslang's process
     * state is not documented as thread-safe either. */
    Cache& c = cache();
    std::lock_guard<std::mutex> guard(c.lock);
    const std::string key = cache_key(hlsl, stage);
    auto it = c.map.find(key);
    if (it != c.map.end()) {
        c.stats.memory_hits++;
    } else {
        std::string msl;
        const std::string& dir = cache_dir(c);
        const std::string path = dir.empty() ? std::string() : cache_path(dir, key);
        if (!dir.empty() && cache_load(path, key, msl)) {
            c.stats.disk_hits++;
        } else {
            if (!translate(hlsl, stage, msl, log, log_size)) return -1;
            c.stats.translations++;
            if (!dir.empty()) cache_store(path, key, msl);
        }
        it = c.map.emplace(key, std::move(msl)).first;
    }
    const std::string& msl = it->second;
    if (msl.size() + 1 > out_size) {
        put_log(log, log_size, "GLSL output buffer too small", nullptr);
        return -1;
    }
    memcpy(out, msl.c_str(), msl.size() + 1);
    return 0;
}

extern "C" void rsx_hlsl_to_glsl_cache_stats(RsxGlslCacheStats* out)
{
    Cache& c = cache();
    std::lock_guard<std::mutex> guard(c.lock);
    if (out) *out = c.stats;
}

extern "C" void rsx_hlsl_to_glsl_cache_reset(void)
{
    Cache& c = cache();
    std::lock_guard<std::mutex> guard(c.lock);
    c.map.clear();
    c.dir_read = false;
    c.stats = {};
}

#else /* !PS3RECOMP_HAVE_GLSL_TRANSLATION */

extern "C" int rsx_hlsl_to_glsl_available(void) { return 0; }

extern "C" void rsx_hlsl_to_glsl_cache_stats(RsxGlslCacheStats* out)
{
    if (out) memset(out, 0, sizeof *out);
}

extern "C" void rsx_hlsl_to_glsl_cache_reset(void) {}

extern "C" int rsx_hlsl_to_glsl(const char* hlsl, int stage,
                               char* out, u32 out_size,
                               char* log, u32 log_size)
{
    (void)hlsl; (void)stage;
    if (out && out_size) out[0] = '\0';
    if (log && log_size)
        snprintf(log, log_size, "HLSL to GLSL translation was not built "
                                "(glslang and spirv-cross not found at configure time)");
    return -1;
}

#endif

