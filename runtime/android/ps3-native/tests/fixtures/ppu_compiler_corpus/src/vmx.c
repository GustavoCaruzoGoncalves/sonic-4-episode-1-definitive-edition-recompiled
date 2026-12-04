#include <altivec.h>
#include <stdint.h>

#define NOINLINE __attribute__((noinline))
typedef __vector unsigned int u32x4;

NOINLINE u32x4 vmx_add(u32x4 left, u32x4 right) {
    return vec_add(left, right);
}

NOINLINE u32x4 vmx_xor_bias(u32x4 value) {
    return vec_xor(value, vec_splats(UINT32_C(0x55aa55aa)));
}

NOINLINE u32x4 vmx_select(u32x4 left, u32x4 right, u32x4 mask) {
    return vec_sel(left, right, mask);
}

int main(void) {
    const u32x4 left = {1, 2, 3, 4};
    const u32x4 right = {10, 20, 30, 40};
    const u32x4 mask = {0, UINT32_MAX, 0, UINT32_MAX};
    const u32x4 sum = vmx_add(left, right);
    const u32x4 biased = vmx_xor_bias(sum);
    const u32x4 selected = vmx_select(sum, biased, mask);

    if (vec_extract(sum, 0) != 11 || vec_extract(sum, 3) != 44) return 1;
    if (vec_extract(selected, 0) != 11 || vec_extract(selected, 1) != (22 ^ UINT32_C(0x55aa55aa))) return 2;
    if (vec_extract(selected, 2) != 33 || vec_extract(selected, 3) != (44 ^ UINT32_C(0x55aa55aa))) return 3;
    return 0;
}
