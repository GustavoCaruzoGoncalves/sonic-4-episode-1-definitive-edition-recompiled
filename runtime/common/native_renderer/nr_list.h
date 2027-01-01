// Native command list. The hooked functions put what they would have told the RSX into nr_data and write no RSX command; the
// queue only carries a two-word marker saying how far the list may be played, so the order with everything else is kept.
#pragma once
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
extern uint8_t* vm_base;
extern int nr_on;                 // 0 off; 7 on; 8 to 11 tests, see README.md
void nr_start(void);              // reads SONIC4_NATIVE_DRAW; called when the game opens the RSX
#define NR_WORDS (1u << 20)       // 4 MB; a full list makes the original functions run
extern uint32_t nr_data[NR_WORDS];
#define NR_BY_MESH 1
// One tag word, then its data. Constants and pixel values stay in the game's byte order.
#define NR_T_REG (0u << 28)       // | method; value
#define NR_T_VC (1u << 28)        // | count << 12 | slot; 4 * count words
#define NR_T_VP (3u << 28)        // block address, size
#define NR_T_LIST (4u << 28)      // index of a ready list of registers
#define NR_T_DRAW (5u << 28)      // primitive; then first, count, indices up to the first batch limit
#define NR_T_PIX (6u << 28)       // | places; program location, 4 words, the places
#define NR_M_PLAY 0x012Cu         // queue methods that no RSX object has: play up to (value), and, in check mode, "what follows is covered"
#define NR_M_COVER 0x0130u
typedef struct nr_regs { uint32_t n, rv[2 * 64]; } nr_regs;
#define NR_LISTS 4096u
extern nr_regs nr_lists[NR_LISTS];
extern uint32_t nr_play_w;        // how far the consumer has played
typedef struct nr_list_stats { uint64_t calls, markers, joined, kept_original, words, fx, fx_bad, stray, foreign, cpu[2], frames[2]; } nr_list_stats;
extern nr_list_stats nr_ls;
// 7 native, 8 check (everything still written), 9 groups of eight frames native and groups with nothing hooked, 10 control: nothing hooked,
// 11 native, and every Vulkan call compared with what the RSX path does for the same state
int nr_list_active(void);
uint64_t nr_cpu_ns(void);          // of this thread, for the tests; 0 on Windows
enum { NL_MATRIX, NL_VECTORS, NL_VP, NL_FP, NL_FPADDR, NL_PIXEL, NL_TEXTURE, NL_SAMPLER, NL_ARRAYS, NL_STATE, NL_OBJECT, NL_DRAW, NL_VECTORS1 };
// 1: done, the original must not run. 0: the original has to run.
int nr_list_take(int what, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t r7);
int nr_list_room(void);           // 1 when a marker fits in the queue
void nr_list_mark(uint32_t method);
extern int nr_list_learning; extern uint32_t nr_arg_98; extern int nr_has_98;   // 00152A98 inside 00156ACC
void nr_list_learned(void);
void nr_list_check_begin(void); void nr_list_check_end(void);
#ifdef __cplusplus
}
#endif
