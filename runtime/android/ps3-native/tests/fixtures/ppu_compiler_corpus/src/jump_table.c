#include <stdint.h>

#define NOINLINE __attribute__((noinline))

NOINLINE int32_t jump_case_0(int32_t value) { return value * 3 + 1; }
NOINLINE int32_t jump_case_1(int32_t value) { return value * 5 - 2; }
NOINLINE int32_t jump_case_2(int32_t value) { return value * 7 + 4; }
NOINLINE int32_t jump_case_3(int32_t value) { return value * 9 - 6; }
NOINLINE int32_t jump_case_4(int32_t value) { return value * 11 + 8; }
NOINLINE int32_t jump_case_5(int32_t value) { return value * 13 - 10; }
NOINLINE int32_t jump_case_6(int32_t value) { return value * 15 + 12; }
NOINLINE int32_t jump_case_7(int32_t value) { return value * 17 - 14; }

NOINLINE int32_t dispatch_dense_switch(uint32_t key, int32_t value) {
    switch (key) {
        case 0: return jump_case_0(value);
        case 1: return jump_case_1(value);
        case 2: return jump_case_2(value);
        case 3: return jump_case_3(value);
        case 4: return jump_case_4(value);
        case 5: return jump_case_5(value);
        case 6: return jump_case_6(value);
        case 7: return jump_case_7(value);
        default: return -99;
    }
}

int main(void) {
    if (dispatch_dense_switch(0, 2) != 7) return 1;
    if (dispatch_dense_switch(3, 2) != 12) return 2;
    if (dispatch_dense_switch(7, 2) != 20) return 3;
    if (dispatch_dense_switch(8, 2) != -99) return 4;
    return 0;
}
