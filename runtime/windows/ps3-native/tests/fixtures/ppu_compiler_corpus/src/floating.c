#include <stdint.h>

#define NOINLINE __attribute__((noinline))

volatile float float_sink;
volatile double double_sink;

NOINLINE float add_float(float left, float right) {
    return left + right;
}

NOINLINE float multiply_float(float left, float right) {
    return left * right;
}

NOINLINE double add_double(double left, double right) {
    return left + right;
}

NOINLINE int32_t compare_double(double left, double right) {
    if (left < right) return -1;
    if (left == right) return 0;
    return 1;
}

int main(void) {
    float_sink = add_float(1.25f, 2.5f);
    double_sink = add_double(4.0, 8.5);
    if (float_sink != 3.75f) return 1;
    if (multiply_float(2.0f, 3.5f) != 7.0f) return 2;
    if (double_sink != 12.5) return 3;
    if (compare_double(2.0, 3.0) != -1 || compare_double(3.0, 3.0) != 0) return 4;
    return 0;
}
