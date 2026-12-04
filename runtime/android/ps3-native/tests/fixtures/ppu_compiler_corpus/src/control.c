#include <stdint.h>

#define NOINLINE __attribute__((noinline))

struct Pair {
    int32_t signed_value;
    uint16_t upper;
    uint16_t lower;
};

volatile uint32_t initialized_global = UINT32_C(0x01020304);
volatile uint32_t zero_initialized[4];
volatile uint8_t byte_data[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef};

NOINLINE int64_t signed_arithmetic(int32_t a, int32_t b) {
    return ((int64_t)a * INT64_C(3)) - (int64_t)b;
}

NOINLINE uint32_t unsigned_wrap(uint32_t value) {
    return value * UINT32_C(3) + UINT32_C(5);
}

NOINLINE int32_t classify(int32_t value) {
    if (value < 0) return -1;
    if (value == 0) return 0;
    return 1;
}

NOINLINE int32_t switch_value(uint32_t value) {
    switch (value) {
        case 0: return 7;
        case 1: return 13;
        case 4: return 40;
        case 9: return 90;
        default: return -3;
    }
}

NOINLINE int32_t nested_loop_sum(const int32_t *values, uint32_t count) {
    int32_t sum = 0;
    for (uint32_t i = 0; i < count; ++i) {
        for (uint32_t j = 0; j < 4; ++j) {
            sum += values[i] * (int32_t)(j + 1);
        }
    }
    return sum;
}

NOINLINE uint32_t recursive_sum(uint32_t value) {
    return value == 0 ? 0 : value + recursive_sum(value - 1);
}

NOINLINE int32_t add_five(int32_t value) {
    return value + 5;
}

NOINLINE int32_t apply_indirect(int32_t (*function)(int32_t), int32_t value) {
    return function(value);
}

NOINLINE int32_t score_pair(struct Pair pair) {
    return pair.signed_value + (int32_t)pair.upper * 2 - (int32_t)pair.lower;
}

NOINLINE uint32_t read_guest_order_word(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24) |
           ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

NOINLINE int32_t call_chain(int32_t value) {
    return classify(value) + (int32_t)unsigned_wrap((uint32_t)value) + switch_value(1);
}

int main(void) {
    const int32_t values[3] = {1, 2, 3};
    struct Pair pair = {4, 5, 6};

    zero_initialized[0] = initialized_global;
    zero_initialized[1] = (uint32_t)recursive_sum(5);
    zero_initialized[2] = (uint32_t)apply_indirect(add_five, 7);
    zero_initialized[3] = (uint32_t)score_pair(pair);

    if (signed_arithmetic(-7, 5) != -26) return 1;
    if (unsigned_wrap(UINT32_MAX) != 2) return 2;
    if (classify(-4) != -1 || classify(0) != 0 || classify(8) != 1) return 3;
    if (switch_value(4) != 40 || switch_value(2) != -3) return 4;
    if (nested_loop_sum(values, 3) != 60) return 5;
    if (recursive_sum(5) != 15) return 6;
    if (apply_indirect(add_five, 7) != 12) return 7;
    if (score_pair(pair) != 8) return 8;
    if (read_guest_order_word((const uint8_t *)byte_data) != UINT32_C(0x01234567)) return 9;
    if (call_chain(1) != 22) return 10;
    if (zero_initialized[0] != UINT32_C(0x01020304) || zero_initialized[3] != 8) return 11;
    if ((uintptr_t)&zero_initialized[3] - (uintptr_t)&zero_initialized[0] != 12) return 12;
    return 0;
}
