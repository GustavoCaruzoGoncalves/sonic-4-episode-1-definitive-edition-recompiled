#include <stdint.h>
#include <spu_intrinsics.h>

#define NOINLINE __attribute__((noinline))

volatile uint32_t spu_corpus_global = UINT32_C(0x13579BDF);
volatile uint32_t spu_corpus_bss[8];

NOINLINE static uint32_t weighted_sum(const uint32_t *values, uint32_t count) {
    uint32_t total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t value = values[i];
        if ((value & 1u) != 0) total += value * 3u;
        else total ^= value + 7u;
    }
    return total;
}

NOINLINE static uint32_t recursive_sum(uint32_t n) {
    if (n == 0) return 0;
    return n + recursive_sum(n - 1);
}

NOINLINE static uint32_t vector_sum(void) {
    const vec_uint4 left = { 1u, 2u, 3u, 4u };
    const vec_uint4 right = { 10u, 20u, 30u, 40u };
    const vec_uint4 sum = spu_add(left, right);
    return spu_extract(sum, 0) + spu_extract(sum, 1) +
           spu_extract(sum, 2) + spu_extract(sum, 3);
}

int main(void) {
    const uint32_t values[5] = { 3u, 4u, 7u, 8u, 11u };
    const uint32_t total = weighted_sum(values, 5u);
    const uint32_t recursion = recursive_sum(6u);
    const uint32_t vectors = vector_sum();

    spu_corpus_bss[0] = total;
    spu_corpus_bss[1] = recursion;
    spu_corpus_bss[2] = vectors;
    spu_corpus_bss[3] = spu_corpus_global;

    if (total != 57u) return 1;
    if (recursion != 21u) return 2;
    if (vectors != 110u) return 3;
    if (spu_corpus_bss[3] != UINT32_C(0x13579BDF)) return 4;
    return 0;
}
