#include "spu_recomp.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#ifndef SPU_ENTRY_SYMBOL
#define SPU_ENTRY_SYMBOL spu_func_000001F8
#endif
#ifndef SPU_ENTRY_PC
#define SPU_ENTRY_PC 0x1F8u
#endif

void SPU_ENTRY_SYMBOL(spu_context* ctx);

static spu_context context;

extern "C" {
SPU_THREAD_LOCAL void (*g_spu_trampoline_fn)(spu_context*) = nullptr;
int g_spu_ls_watch_n = 0;
void spu_ls_watch_slow(uint32_t, int, const uint8_t*, uint32_t, uint32_t) {}
void spu_img_restore(spu_context*, int32_t) {}
}

extern "C" void spu_drain_call(spu_context*, uint32_t) {}
extern "C" void spu_indirect_branch(spu_context*) {}
extern "C" void spu_indirect_branch_mt(spu_context*) {}
void spu_register_function(uint32_t, void (*)(spu_context*)) {}
extern "C" void spu_stop(spu_context*) {}
extern "C" void spu_halt(spu_context*) {}
extern "C" u128 spu_rdch(spu_context*, uint32_t) { return {}; }
extern "C" uint32_t spu_rchcnt(spu_context*, uint32_t) { return 0; }
extern "C" void spu_wrch(spu_context*, uint32_t, u128) {}
extern "C" void spu_trace_init(const char*) {}
extern "C" void spu_trace_pc(spu_context*, uint32_t) {}
extern "C" void spu_trace_rt(spu_context*, uint32_t) {}

int main(int argc, char** argv) {
    if (argc != 2) return 90;
    FILE* image = std::fopen(argv[1], "rb");
    if (!image) return 91;
    std::memset(&context, 0, sizeof(context));
    context.ls = context.ls_store;
    const size_t got = std::fread(context.ls, 1, SPU_LS_SIZE, image);
    const bool extra = std::fgetc(image) != EOF;
    std::fclose(image);
    if (got != SPU_LS_SIZE || extra) return 92;

    context.gpr[0]._u32[0] = SPU_LS_SIZE - 4;
    context.gpr[1]._u32[0] = SPU_LS_SIZE - 16;
    context.host_depth = 0;
    context.pc = SPU_ENTRY_PC;
    SPU_ENTRY_SYMBOL(&context);

    const uint32_t result = context.gpr[3]._u32[0];
    if (result != 0) {
        std::fprintf(stderr, "lifted SPU main returned %u (status=%u, pc=0x%X)\n",
                     result, context.status, context.pc);
        return 1;
    }
    std::printf("lifted SPU main returned %u; corpus assertions passed\n", result);
    return 0;
}
