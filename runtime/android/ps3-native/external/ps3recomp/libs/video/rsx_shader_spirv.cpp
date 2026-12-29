/*
 * ps3recomp - HLSL -> SPIR-V through glslang, for the Vulkan backend
 *
 * See rsx_shader_spirv.h for the binding contract. The front end is driven
 * exactly as rsx_shader_msl.cpp drives it (C++ API for setEntryPoint, Vulkan
 * rules, auto-mapped bindings and locations, then mapIO, legalized SPIR-V),
 * with three differences, all because the output goes to a Vulkan driver
 * rather than to spirv-cross:
 *
 *   - Vulkan 1.0 client, SPIR-V 1.0: the backend creates a 1.0 instance and
 *     promises to run on 1.0-level drivers. (The MSL path targets 1.3 because
 *     that is spirv-cross's floor, not a driver's.)
 *   - Texture and sampler registers are shifted apart (setShiftBinding),
 *     because Vulkan has one binding namespace per set.
 *   - The vertex stage flips Y (setInvertY): D3D clip space is +y up.
 *
 * Translations are cached. glslang takes 20-150 ms per shader, on the thread
 * that walks the FIFO, and the engine asks for the same HLSL again for every
 * pipeline that shares a program (Twisted Metal: 236 translations in its
 * first minute, 74 distinct). The cache key is the stage plus the whole HLSL
 * text, so a hit returns exactly the words that text translated to. With
 * PS3RECOMP_SPIRV_CACHE=<existing directory> the cache is also kept on disk,
 * one file per shader, and the next run starts warm. A file whose key,
 * glslang version or translator build differs from the request is a miss,
 * and is rewritten.
 */

#include "rsx_shader_spirv.h"
#include "graphics_settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(PS3RECOMP_HAVE_SPIRV_TRANSLATION)

#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#ifndef _WIN32
#include <dirent.h>
#endif
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if defined(__ANDROID__) || defined(PS3RECOMP_TEST_SPIRV_INLINE)
namespace rsx_spv_legalize {

struct SpvInst {
    size_t off;
    u32 wc;
    u32 op;
};

static bool parse_insts(const std::vector<unsigned int>& spv, std::vector<SpvInst>& out)
{
    if (spv.size() < 5 || spv[0] != 0x07230203u) return false;
    out.clear();
    size_t off = 5;
    while (off < spv.size()) {
        const u32 hdr = spv[off];
        const u32 wc = hdr >> 16;
        const u32 op = hdr & 0xFFFFu;
        if (wc == 0 || off + wc > spv.size()) return false;
        out.push_back({ off, wc, op });
        off += wc;
    }
    return true;
}

static inline u32 make_hdr(u32 op, u32 wc) { return (wc << 16) | (op & 0xFFFFu); }

/* Word w of the instruction names an id. The other words are literals, and a
 * literal can hold the same number as an id: Exp2 is GLSL.std.450
 * instruction 29, and %29 is often the pointer to an input. */
static bool is_id_word(const SpvInst& in, size_t w)
{
    switch (in.op) {
    case 59: return w != 3;                 /* OpVariable: storage class */
    case 61: return w < 4;                  /* OpLoad: memory operands */
    case 62: return w < 3;                  /* OpStore: memory operands */
    case 12: return w != 4;                 /* OpExtInst: instruction number */
    case 79: return w < 5;                  /* OpVectorShuffle: components */
    case 81: return w < 4;                  /* OpCompositeExtract: indices */
    case 82: return w < 5;                  /* OpCompositeInsert: indices */
    case 246: return w < 3;                 /* OpLoopMerge: control */
    case 247: return w < 2;                 /* OpSelectionMerge: control */
    default:
        if (in.op >= 87 && in.op <= 98) {   /* image reads: operand mask */
            const bool dref_or_component = in.op == 89 || in.op == 90 || in.op == 93 ||
                                           in.op == 94 || in.op == 96 || in.op == 97;
            return w != (dref_or_component ? 6u : 5u);
        }
        return true;
    }
}

static bool names_id(const std::vector<unsigned int>& spv, const SpvInst& in, size_t w, u32 id)
{
    return spv[in.off + w] == id && is_id_word(in, w);
}

static bool is_single_index_load_chain(const std::vector<unsigned int>& spv,
                                       const std::vector<SpvInst>& insts,
                                       size_t fn_start, size_t fn_end,
                                       u32 ptr_id, size_t* out_load_idx)
{
    size_t uses = 0;
    size_t load_idx = 0;
    for (size_t i = fn_start; i < fn_end; i++) {
        const SpvInst& in = insts[i];
        if (in.op == 61 && in.wc >= 4) { /* OpLoad: ty, res, ptr, [mem] */
            if (spv[in.off + 3] == ptr_id) {
                if (in.wc != 4) return false; /* skip memory operands */
                uses++;
                load_idx = i;
            }
            if (spv[in.off + 1] == ptr_id || spv[in.off + 2] == ptr_id) return false;
        } else {
            /* Any other reference to ptr_id disqualifies read-only scalarization. */
            const size_t first_op = (in.op == 59 || in.op == 65 || in.op == 66) ? 3u : 1u;
            for (size_t w = first_op; w < in.wc; w++) {
                if (names_id(spv, in, w, ptr_id)) return false;
            }
        }
    }
    if (uses != 1) return false;
    *out_load_idx = load_idx;
    return true;
}

/* Inline glslang's 2-function HLSL wrapper (%main -> %_main_...) and replace
 * read-only PSInput struct copies with direct SSA reads of the EntryPoint
 * Input OpLoad values. Android builds glslang with ENABLE_OPT=OFF, which
 * otherwise leaves BuiltIn FragCoord copied into a Function-scoped struct
 * passed across OpFunctionCall -- triggering per-triangle FragCoord.w
 * corruption on Qualcomm Adreno 619/710 Vulkan drivers. */
bool inline_hlsl_entry_point(std::vector<unsigned int>& spv)
{
    std::vector<SpvInst> insts;
    if (!parse_insts(spv, insts)) return false;

    u32 entry_id = 0;
    std::unordered_set<u32> int32_types;
    std::unordered_map<u32, u32> const_u32;
    struct FnRange { size_t start, end; u32 id; };
    std::vector<FnRange> funcs;
    size_t cur_fn = (size_t)-1;

    for (size_t i = 0; i < insts.size(); i++) {
        const SpvInst& in = insts[i];
        if (in.op == 15 && in.wc >= 4 && spv[in.off + 1] == 4u) { /* OpEntryPoint Fragment */
            if (entry_id) return false;
            entry_id = spv[in.off + 2];
        } else if (in.op == 21 && in.wc == 4 && spv[in.off + 2] == 32u) { /* OpTypeInt 32 */
            int32_types.insert(spv[in.off + 1]);
        } else if (in.op == 43 && in.wc == 4 && int32_types.count(spv[in.off + 1])) { /* OpConstant */
            const_u32[spv[in.off + 2]] = spv[in.off + 3];
        } else if (in.op == 54 && in.wc == 5) { /* OpFunction */
            cur_fn = i;
        } else if (in.op == 56 && cur_fn != (size_t)-1) { /* OpFunctionEnd */
            funcs.push_back({ cur_fn, i, spv[insts[cur_fn].off + 2] });
            cur_fn = (size_t)-1;
        }
    }
    if (!entry_id || funcs.size() != 2 || funcs[0].id != entry_id) return false;

    const FnRange main_fn = funcs[0];
    const FnRange callee = funcs[1];

    /* main_fn must make exactly one OpFunctionCall into callee. */
    size_t call_idx = (size_t)-1;
    u32 call_res_id = 0;
    u32 actual_param = 0;
    bool has_actual = false;
    for (size_t i = main_fn.start + 1; i < main_fn.end; i++) {
        const SpvInst& in = insts[i];
        if (in.op != 57) continue;
        if (call_idx != (size_t)-1) return false;
        if (in.wc != 4 && in.wc != 5) return false;
        if (spv[in.off + 3] != callee.id) return false;
        call_idx = i;
        call_res_id = spv[in.off + 2];
        if (in.wc == 5) { has_actual = true; actual_param = spv[in.off + 4]; }
    }
    if (call_idx == (size_t)-1) return false;

    /* Validate callee: no calls, 0/1 parameter matching call, single
     * OpReturnValue as the last instruction before OpFunctionEnd. */
    u32 formal_param = 0;
    bool has_formal = false;
    size_t callee_label = (size_t)-1;
    u32 callee_label_id = 0;
    size_t ret_idx = (size_t)-1;
    u32 ret_val_id = 0;
    for (size_t i = callee.start + 1; i < callee.end; i++) {
        const SpvInst& in = insts[i];
        if (in.op == 57) return false;
        if (in.op == 253) return false; /* OpReturn (void) */
        if (in.op == 55 && in.wc == 3) {
            if (has_formal) return false;
            has_formal = true;
            formal_param = spv[in.off + 2];
        } else if (in.op == 248 && callee_label == (size_t)-1 && in.wc == 2) {
            callee_label = i;
            callee_label_id = spv[in.off + 1];
        } else if (in.op == 254 && in.wc == 2) {
            if (ret_idx != (size_t)-1) return false;
            ret_idx = i;
            ret_val_id = spv[in.off + 1];
        }
    }
    if (has_actual != has_formal || callee_label == (size_t)-1 ||
        ret_idx != callee.end - 1) return false;
    /* Ensure nothing branches to callee's entry label. */
    for (size_t i = callee_label + 1; i < callee.end; i++) {
        const SpvInst& in = insts[i];
        for (size_t w = 1; w < in.wc; w++) {
            if (names_id(spv, in, w, callee_label_id)) return false;
        }
    }

    /* What main_fn's tail does with the result: OpStore it whole (several
     * outputs) or OpCompositeExtract its only member (one output, what most
     * programs are since the unused colour outputs are left out). Both take
     * the callee's return value in its place. */
    for (size_t i = call_idx + 1; i < main_fn.end; i++) {
        const SpvInst& in = insts[i];
        for (size_t w = 1; w < in.wc; w++) {
            if (!names_id(spv, in, w, call_res_id)) continue;
            const bool stored = in.op == 62 && w == 2;
            const bool extracted = in.op == 81 && w == 3;
            if (!stored && !extracted) return false;
        }
    }

    /* Attempt read-only scalarization of the copied PSInput struct. */
    std::unordered_set<size_t> drop_main_insts;
    std::unordered_set<size_t> drop_callee_insts;
    std::unordered_set<u32> deleted_ids;
    std::unordered_map<size_t, std::vector<u32>> rewrite_callee_insts;
    bool scalar_ok = false;

    if (has_actual && has_formal) {
        std::unordered_set<u32> main_vars;
        std::unordered_map<u32, size_t> main_var_idx;
        for (size_t i = main_fn.start + 1; i < call_idx; i++) {
            const SpvInst& in = insts[i];
            if (in.op == 59 && in.wc >= 4 && spv[in.off + 3] == 7u) {
                main_vars.insert(spv[in.off + 2]);
                main_var_idx[spv[in.off + 2]] = i;
            }
        }

        /* Expect: %copy_id = OpLoad %ps_in %input_0; OpStore %actual_param %copy_id. */
        u32 input_0 = 0;
        u32 copy_id = 0;
        size_t copy_load_idx = (size_t)-1;
        size_t param_store_idx = (size_t)-1;
        if (main_vars.count(actual_param) && call_idx >= main_fn.start + 3) {
            const SpvInst& st = insts[call_idx - 1];
            const SpvInst& ld = insts[call_idx - 2];
            if (st.op == 62 && st.wc == 3 && spv[st.off + 1] == actual_param &&
                ld.op == 61 && ld.wc == 4 && spv[st.off + 2] == spv[ld.off + 2] &&
                main_vars.count(spv[ld.off + 3])) {
                copy_id = spv[ld.off + 2];
                input_0 = spv[ld.off + 3];
                copy_load_idx = call_idx - 2;
                param_store_idx = call_idx - 1;
            }
        }

        if (input_0 && input_0 != actual_param) {
            /* Match %ptr_k = OpAccessChain %ptr_ty %input_0 %c_k; OpStore %ptr_k %val_k */
            std::unordered_map<u32, u32> field_val;
            std::unordered_set<size_t> marshall_drop;
            std::unordered_set<u32> marshall_ids;
            bool marshall_ok = true;
            for (size_t i = main_fn.start + 1; i < copy_load_idx; i++) {
                const SpvInst& in = insts[i];
                bool uses_in0 = false;
                bool uses_act = false;
                for (size_t w = 1; w < in.wc; w++) {
                    if (names_id(spv, in, w, input_0)) uses_in0 = true;
                    if (names_id(spv, in, w, actual_param)) uses_act = true;
                }
                if (in.op == 59 && (spv[in.off + 2] == input_0 || spv[in.off + 2] == actual_param))
                    continue;
                if (uses_act) { marshall_ok = false; break; }
                if (!uses_in0) continue;
                if (in.op == 65 && in.wc == 5 && spv[in.off + 3] == input_0 &&
                    const_u32.count(spv[in.off + 4]) && i + 1 < copy_load_idx) {
                    const SpvInst& st = insts[i + 1];
                    const u32 ptr_k = spv[in.off + 2];
                    if (st.op == 62 && st.wc == 3 && spv[st.off + 1] == ptr_k) {
                        field_val[const_u32[spv[in.off + 4]]] = spv[st.off + 2];
                        marshall_drop.insert(i);
                        marshall_drop.insert(i + 1);
                        marshall_ids.insert(ptr_k);
                        i++;
                        continue;
                    }
                }
                marshall_ok = false;
                break;
            }
            /* Also ensure copy_id, input_0, actual_param, and marshall_ids aren't
             * used in main_fn's tail after call_idx. */
            if (marshall_ok) {
                for (size_t i = call_idx + 1; i < main_fn.end; i++) {
                    const SpvInst& in = insts[i];
                    for (size_t w = 1; w < in.wc; w++) {
                        if (!is_id_word(in, w)) continue;
                        const u32 id = spv[in.off + w];
                        if (id == input_0 || id == actual_param || id == copy_id ||
                            marshall_ids.count(id)) {
                            marshall_ok = false;
                            break;
                        }
                    }
                }
            }
            /* Now verify every use of formal_param in callee is a read-only
             * 1- or 2-index OpAccessChain consumed solely by OpLoad. */
            if (marshall_ok && !field_val.empty()) {
                bool callee_ok = true;
                for (size_t i = callee_label + 1; i < ret_idx; i++) {
                    const SpvInst& in = insts[i];
                    bool uses_fp = false;
                    for (size_t w = 1; w < in.wc; w++) {
                        if (names_id(spv, in, w, formal_param)) { uses_fp = true; break; }
                    }
                    if (!uses_fp) continue;
                    if (in.op == 65 && (in.wc == 5 || in.wc == 6) &&
                        spv[in.off + 3] == formal_param &&
                        const_u32.count(spv[in.off + 4])) {
                        const u32 fld = const_u32[spv[in.off + 4]];
                        auto fv = field_val.find(fld);
                        if (fv == field_val.end()) { callee_ok = false; break; }
                        const u32 ac_ptr = spv[in.off + 2];
                        size_t load_idx = 0;
                        if (!is_single_index_load_chain(spv, insts, callee_label + 1, ret_idx,
                                                        ac_ptr, &load_idx)) {
                            callee_ok = false;
                            break;
                        }
                        const SpvInst& ld = insts[load_idx];
                        if (in.wc == 5) {
                            /* OpCopyObject %res_ty %load_id %field_val[fld] */
                            rewrite_callee_insts[load_idx] = {
                                make_hdr(83, 4), spv[ld.off + 1], spv[ld.off + 2], fv->second
                            };
                        } else {
                            auto ci = const_u32.find(spv[in.off + 5]);
                            if (ci == const_u32.end() || ci->second > 3u) {
                                callee_ok = false;
                                break;
                            }
                            /* OpCompositeExtract %res_ty %load_id %field_val[fld] <comp> */
                            rewrite_callee_insts[load_idx] = {
                                make_hdr(81, 5), spv[ld.off + 1], spv[ld.off + 2],
                                fv->second, ci->second
                            };
                        }
                        drop_callee_insts.insert(i);
                        deleted_ids.insert(ac_ptr);
                        continue;
                    }
                    callee_ok = false;
                    break;
                }
                if (callee_ok) {
                    scalar_ok = true;
                    drop_main_insts = std::move(marshall_drop);
                    drop_main_insts.insert(copy_load_idx);
                    drop_main_insts.insert(param_store_idx);
                    drop_main_insts.insert(main_var_idx[input_0]);
                    drop_main_insts.insert(main_var_idx[actual_param]);
                    deleted_ids.insert(marshall_ids.begin(), marshall_ids.end());
                    deleted_ids.insert(copy_id);
                    deleted_ids.insert(input_0);
                    deleted_ids.insert(actual_param);
                }
            }
        }
    }

    if (!scalar_ok) {
        /* Fallback: still inline callee by substituting formal_param -> actual_param
         * only in verified pointer/object operands. */
        rewrite_callee_insts.clear();
        drop_callee_insts.clear();
        deleted_ids.clear();
        if (has_formal) {
            for (size_t i = callee_label + 1; i < ret_idx; i++) {
                const SpvInst& in = insts[i];
                bool uses_fp = false;
                for (size_t w = 1; w < in.wc; w++)
                    if (names_id(spv, in, w, formal_param)) { uses_fp = true; break; }
                if (!uses_fp) continue;
                if (in.op == 65 || in.op == 66 || in.op == 61 || in.op == 62 || in.op == 83) {
                    continue;
                }
                return false;
            }
        }
    }

    deleted_ids.insert(callee.id);
    if (has_formal) deleted_ids.insert(formal_param);
    deleted_ids.insert(call_res_id);
    deleted_ids.insert(callee_label_id);

    /* Separate callee entry-block OpVariables (must be hoisted into main's
     * entry-block variable header) from callee body instructions. */
    std::vector<size_t> callee_vars;
    std::vector<size_t> callee_body;
    bool in_var_hdr = true;
    for (size_t i = callee_label + 1; i < ret_idx; i++) {
        if (drop_callee_insts.count(i)) continue;
        const SpvInst& in = insts[i];
        if (in_var_hdr && in.op == 59 && in.wc >= 4 && spv[in.off + 3] == 7u) {
            callee_vars.push_back(i);
        } else {
            in_var_hdr = false;
            callee_body.push_back(i);
        }
    }

    /* Locate end of main_fn's entry-block OpVariable header. */
    size_t main_label = (size_t)-1;
    for (size_t i = main_fn.start + 1; i < call_idx; i++) {
        if (insts[i].op == 248) { main_label = i; break; }
    }
    if (main_label == (size_t)-1) return false;
    size_t hoist_after = main_label + 1;
    while (hoist_after < call_idx && insts[hoist_after].op == 59) hoist_after++;

    /* Emit new SPIR-V module. */
    std::vector<unsigned int> out;
    out.reserve(spv.size());
    for (size_t w = 0; w < 5; w++) out.push_back(spv[w]);

    auto emit_inst = [&](size_t idx) {
        const SpvInst& in = insts[idx];
        auto rw = rewrite_callee_insts.find(idx);
        if (rw != rewrite_callee_insts.end()) {
            out.insert(out.end(), rw->second.begin(), rw->second.end());
            return;
        }
        for (size_t w = 0; w < in.wc; w++) {
            u32 word = spv[in.off + w];
            if (!scalar_ok && has_formal && word == formal_param &&
                (in.op == 65 || in.op == 66 || in.op == 61 || in.op == 62 || in.op == 83)) {
                if ((in.op == 65 || in.op == 66 || in.op == 61 || in.op == 83) && w == 3)
                    word = actual_param;
                else if (in.op == 62 && (w == 1 || w == 2))
                    word = actual_param;
            }
            if (idx > call_idx && idx < main_fn.end && word == call_res_id &&
                ((in.op == 62 && w == 2) || (in.op == 81 && w == 3))) {
                word = ret_val_id;
            }
            out.push_back(word);
        }
    };

    for (size_t i = 0; i < insts.size(); i++) {
        const SpvInst& in = insts[i];
        /* Drop debug names / decorations targeting removed IDs. */
        if ((in.op == 5 || in.op == 71 || in.op == 332) && in.wc >= 2 &&
            deleted_ids.count(spv[in.off + 1])) {
            continue;
        }
        /* Drop callee function completely. */
        if (i >= callee.start && i <= callee.end) continue;
        /* Drop removed main_fn marshalling instructions. */
        if (drop_main_insts.count(i)) continue;
        /* Hoist callee OpVariables right after main_fn's OpVariables. */
        if (i == hoist_after) {
            for (size_t vi : callee_vars) emit_inst(vi);
        }
        /* Replace OpFunctionCall with callee body. */
        if (i == call_idx) {
            for (size_t bi : callee_body) emit_inst(bi);
            continue;
        }
        emit_inst(i);
    }

    spv.swap(out);
    return true;
}

} // namespace rsx_spv_legalize
#endif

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

/* Shader quality Low, fixed for the run: the texts it makes are cached apart. */
bool low_quality()
{
    static const bool low = gfx_live(GFX_QUALITY) == GFX_QUALITY_LOW;
    return low;
}

int translate(const char* hlsl, int stage, std::vector<unsigned int>& spirv,
              char* log, u32 log_size)
{
    if (!glslang_ready()) {
        put_log(log, log_size, "glslang::InitializeProcess failed", nullptr);
        return -1;
    }

    const EShLanguage lang = (stage == RSX_SHADER_STAGE_VERTEX) ? EShLangVertex
                                                                : EShLangFragment;
    const EShMessages msgs =
        (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl);

    glslang::TShader shader(lang);
    const char* strings[1] = { hlsl };
    shader.setStrings(strings, 1);
    shader.setEnvInput(glslang::EShSourceHlsl, lang, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
    /* SPIR-V FragCoord.w is 1/w (FXC's SV_POSITION.w is w): tells the FP
     * decompiler's _rsx_inv_w helper which one it gets. */
    shader.setPreamble(low_quality()
        ? "#define RSX_FRAGCOORD_W_IS_RCP 1\n#define RSX_SHADER_QUALITY_LOW 1\n"
        : "#define RSX_FRAGCOORD_W_IS_RCP 1\n");
    shader.setEntryPoint("main");
    shader.setAutoMapBindings(true);
    shader.setAutoMapLocations(true);
    shader.setShiftBinding(glslang::EResTexture, RSX_SPIRV_TEXTURE_BINDING);
    shader.setShiftBinding(glslang::EResSampler, RSX_SPIRV_SAMPLER_BINDING);
    if (lang == EShLangVertex) shader.setInvertY(true);

    if (!shader.parse(GetDefaultResources(), 100, false, msgs)) {
        put_log(log, log_size, "HLSL parse", shader.getInfoLog());
        return -1;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(msgs)) {
        put_log(log, log_size, "HLSL link", program.getInfoLog());
        return -1;
    }
    if (!program.mapIO()) {
        put_log(log, log_size, "HLSL io map", program.getInfoLog());
        return -1;
    }

    spv::SpvBuildLogger logger;
    glslang::SpvOptions opts;
    opts.optimizeSize = low_quality();   /* smaller, faster SPIR-V */
    opts.disableOptimizer = false;     /* run the HLSL legalization passes */
    glslang::GlslangToSpv(*program.getIntermediate(lang), spirv, &logger, &opts);
    if (spirv.empty()) {
        put_log(log, log_size, "SPIR-V generation", logger.getAllMessages().c_str());
        return -1;
    }
#if defined(__ANDROID__) || defined(PS3RECOMP_TEST_SPIRV_INLINE)
    if (stage == RSX_SHADER_STAGE_FRAGMENT &&
        !rsx_spv_legalize::inline_hlsl_entry_point(spirv)) {
        /* The scenery is then too dark on Adreno 619/710: say so. */
        static int said;
        if (said < 8) {
            said++;
            fprintf(stderr, "[rsx] fragment shader kept its entry wrapper (%zu bytes of HLSL)\n",
                    strlen(hlsl));
        }
    }
#endif
    return 0;
}

/* ---- translation cache ------------------------------------------------- */

const u32 kCacheFormat = 3;
const u32 kCacheMagic = 0x56505352u;   /* "RSPV" */
/* This file's compile time stands for translate()'s options and the binding
 * contract in rsx_shader_spirv.h: when either changes, this file is rebuilt,
 * and the files an older build wrote become misses. */
const char kTranslatorBuild[24] = __DATE__ " " __TIME__;

struct Cache {
    std::mutex lock;
    std::unordered_map<std::string, std::vector<unsigned int>> map;
    std::string dir;
    bool dir_read = false;
    RsxSpirvCacheStats stats = {};
};

Cache& cache()
{
    static Cache c;
    return c;
}

const std::string& cache_dir(Cache& c)
{
    if (!c.dir_read) {
        const char* e = getenv("PS3RECOMP_SPIRV_CACHE");
        c.dir = (e && *e) ? e : "";
        c.dir_read = true;
    }
    return c.dir;
}

/* The key is the stage, then the HLSL text. */
std::string cache_key(const char* hlsl, int stage)
{
    std::string key(1, (char)('0' + stage));
    if (low_quality()) key += 'L';
    key += hlsl;
    return key;
}

std::string cache_path(const std::string& dir, const std::string& key)
{
    unsigned long long h = 0xcbf29ce484222325ull;       /* FNV-1a 64 */
    for (unsigned char ch : key) { h ^= ch; h *= 0x100000001b3ull; }
    char name[40];
    snprintf(name, sizeof name, "/%016llx.spv", h);
    return dir + name;
}

/* Header: magic, format, glslang major/minor/patch, translator build (six
 * words), key bytes, word count; then the key and the words. */
const int kHeaderWords = 13;

void cache_header(u32 hdr[kHeaderWords], const std::string& key, size_t nwords)
{
    const glslang::Version v = glslang::GetVersion();
    hdr[0] = kCacheMagic; hdr[1] = kCacheFormat;
    hdr[2] = (u32)v.major; hdr[3] = (u32)v.minor; hdr[4] = (u32)v.patch;
    memcpy(&hdr[5], kTranslatorBuild, sizeof kTranslatorBuild);
    hdr[11] = (u32)key.size(); hdr[12] = (u32)nwords;
}

bool cache_load(const std::string& path, const std::string& key,
                std::vector<unsigned int>& spirv)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    u32 want[kHeaderWords], hdr[kHeaderWords];
    cache_header(want, key, 0);
    bool ok = fread(hdr, sizeof hdr, 1, f) == 1 &&
              memcmp(hdr, want, (kHeaderWords - 1) * sizeof(u32)) == 0 &&
              hdr[kHeaderWords - 1] != 0 && hdr[kHeaderWords - 1] <= (1u << 24);
    if (ok) {
        std::string stored(key.size(), '\0');
        ok = fread(&stored[0], 1, stored.size(), f) == stored.size() && stored == key;
    }
    if (ok) {
        spirv.resize(hdr[kHeaderWords - 1]);
        ok = fread(spirv.data(), sizeof(u32), spirv.size(), f) == spirv.size();
    }
    fclose(f);
    if (!ok) spirv.clear();
    return ok;
}

/* Written under a temporary name and renamed, so a reader never sees half a file. */
void cache_store(const std::string& path, const std::string& key,
                 const std::vector<unsigned int>& spirv)
{
    char suffix[48];
    snprintf(suffix, sizeof suffix, ".%zx.tmp", std::hash<std::thread::id>{}(std::this_thread::get_id()));
    const std::string tmp = path + suffix;
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    u32 hdr[kHeaderWords];
    cache_header(hdr, key, spirv.size());
    bool ok = fwrite(hdr, sizeof hdr, 1, f) == 1 &&
              fwrite(key.data(), 1, key.size(), f) == key.size() &&
              fwrite(spirv.data(), sizeof(u32), spirv.size(), f) == spirv.size();
    ok = (fclose(f) == 0) && ok;
#ifdef _WIN32
    if (ok) remove(path.c_str());      /* rename does not replace on Windows */
#endif
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) remove(tmp.c_str());
}

/* The file is written by a thread of its own: on a memory card it can take over 100 ms, and the
 * caller is the thread that draws. What is still queued when the program ends is made again next time. */
struct StoreJob { std::string path, key; std::vector<unsigned int> spirv; };
struct StoreQueue { std::mutex lock; std::condition_variable more; std::deque<StoreJob> jobs; bool started = false; };
void cache_store_later(const std::string& path, const std::string& key, const std::vector<unsigned int>& spirv)
{
    static StoreQueue* q = new StoreQueue;      /* never destroyed: its thread may outlive static objects */
    std::unique_lock<std::mutex> guard(q->lock);
    if (!q->started) {
        try {
            new std::thread([] {     /* kept: libnx has no pthread_detach */
                for (;;) {
                    std::unique_lock<std::mutex> g(q->lock);
                    q->more.wait(g, [] { return !q->jobs.empty(); });
                    StoreJob job = std::move(q->jobs.front()); q->jobs.pop_front();
                    g.unlock();
                    cache_store(job.path, job.key, job.spirv);
                }
            });
            q->started = true;
        } catch (...) { guard.unlock(); cache_store(path, key, spirv); return; }
    }
    q->jobs.push_back({path, key, spirv});
    q->more.notify_one();
}

} // namespace

extern "C" int rsx_hlsl_to_spirv_available(void) { return 1; }

extern "C" int rsx_hlsl_to_spirv(const char* hlsl, int stage,
                                 u32* words, u32 max_words, u32* out_words,
                                 char* log, u32 log_size)
{
    if (out_words) *out_words = 0;
    if (!hlsl || !words || !out_words || max_words == 0) {
        put_log(log, log_size, "bad arguments", nullptr);
        return -1;
    }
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
        std::vector<unsigned int> spirv;
        const std::string& dir = cache_dir(c);
        const std::string path = dir.empty() ? std::string() : cache_path(dir, key);
        if (!dir.empty() && cache_load(path, key, spirv)) {
            c.stats.disk_hits++;
        } else {
            if (translate(hlsl, stage, spirv, log, log_size)) return -1;
            c.stats.translations++;
            if (!dir.empty()) cache_store_later(path, key, spirv);
        }
        it = c.map.emplace(key, std::move(spirv)).first;
    }
    const std::vector<unsigned int>& spirv = it->second;
    if (spirv.size() > max_words) {
        char n[64];
        snprintf(n, sizeof n, "%zu words, room for %u", spirv.size(), max_words);
        put_log(log, log_size, "SPIR-V output too large", n);
        return -1;
    }
    memcpy(words, spirv.data(), spirv.size() * sizeof(u32));
    *out_words = (u32)spirv.size();
    return 0;
}

extern "C" void rsx_hlsl_to_spirv_visit(int (*each)(void*, const char*, int, const u32*, u32), void* user)
{
    std::string dir;
    { Cache& c = cache(); std::lock_guard<std::mutex> guard(c.lock); dir = cache_dir(c); }
#ifndef _WIN32
    DIR* d = dir.empty() ? nullptr : opendir(dir.c_str());
    if (!d) return;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.size() < 4 || name.compare(name.size() - 4, 4, ".spv") != 0) continue;
        const std::string path = dir + "/" + name;
        u32 hdr[kHeaderWords];
        std::string key;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) continue;
        if (fread(hdr, sizeof hdr, 1, f) == 1 && hdr[0] == kCacheMagic && hdr[11] > 1 && hdr[11] < (1u << 22)) {
            key.resize(hdr[11]);
            if (fread(&key[0], 1, key.size(), f) != key.size()) key.clear();
        }
        fclose(f);
        std::vector<unsigned int> spirv;
        if (key.empty() || !cache_load(path, key, spirv)) continue;      /* another build's */
        const bool low = key.size() > 1 && key[1] == 'L';      /* made for shader quality Low */
        if (low != low_quality()) continue;
        if (!each(user, key.c_str() + 1 + low, key[0] - '0', spirv.data(), (u32)spirv.size())) break;
    }
    closedir(d);
#else
    (void)each; (void)user;
#endif
}

extern "C" void rsx_hlsl_to_spirv_cache_stats(RsxSpirvCacheStats* out)
{
    Cache& c = cache();
    std::lock_guard<std::mutex> guard(c.lock);
    if (out) *out = c.stats;
}

extern "C" void rsx_hlsl_to_spirv_cache_reset(void)
{
    Cache& c = cache();
    std::lock_guard<std::mutex> guard(c.lock);
    c.map.clear();
    c.dir_read = false;
    c.stats = {};
}

#else /* !PS3RECOMP_HAVE_SPIRV_TRANSLATION */

extern "C" int rsx_hlsl_to_spirv_available(void) { return 0; }

extern "C" int rsx_hlsl_to_spirv(const char* hlsl, int stage,
                                 u32* words, u32 max_words, u32* out_words,
                                 char* log, u32 log_size)
{
    (void)hlsl; (void)stage; (void)words; (void)max_words;
    if (out_words) *out_words = 0;
    if (log && log_size)
        snprintf(log, log_size, "HLSL -> SPIR-V translation not built (glslang not found)");
    return -1;
}

extern "C" void rsx_hlsl_to_spirv_cache_stats(RsxSpirvCacheStats* out)
{
    if (out) memset(out, 0, sizeof *out);
}

extern "C" void rsx_hlsl_to_spirv_cache_reset(void) {}
extern "C" void rsx_hlsl_to_spirv_visit(int (*)(void*, const char*, int, const u32*, u32), void*) {}

#endif
