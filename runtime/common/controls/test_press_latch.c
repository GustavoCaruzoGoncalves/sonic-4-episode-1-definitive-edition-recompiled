/* cc -std=c11 -Wall -Wextra test_press_latch.c -lpthread && ./a.out */
#include "press_latch.h"
#include <stdio.h>
static int bad;
#define IS(have, want) do { const uint32_t h = (have); if (h != (want)) { bad++; printf("line %d: %x, expected %x\n", __LINE__, h, (unsigned)(want)); } } while (0)
int main(void)
{
    press_latch l = PRESS_LATCH_INIT;
    IS(press_latch_get(&l, 0), 0);
    /* down and up between two readings: seen for two steps, then gone */
    press_latch_set(&l, 1, 100); press_latch_set(&l, 0, 100);
    IS(press_latch_get(&l, 110), 1); IS(press_latch_get(&l, 127), 1); IS(press_latch_get(&l, 144), 0); IS(press_latch_get(&l, 160), 0);
    /* a slow game: read once however late, and only once */
    press_latch_set(&l, 1, 200); press_latch_set(&l, 0, 230);
    IS(press_latch_get(&l, 280), 1); IS(press_latch_get(&l, 330), 0);
    /* a long press ends when the finger leaves */
    press_latch_set(&l, 1, 400);
    for (uint64_t t = 400; t < 900; t += 17) IS(press_latch_get(&l, t), 1);
    press_latch_set(&l, 0, 900); IS(press_latch_get(&l, 901), 0);
    /* a direction held is not touched by a tap on another button */
    press_latch_set(&l, 2, 1000); IS(press_latch_get(&l, 1100), 2); IS(press_latch_get(&l, 1101), 2);
    press_latch_set(&l, 3, 1200); press_latch_set(&l, 2, 1210);
    IS(press_latch_get(&l, 1215), 3); IS(press_latch_get(&l, 1240), 2);
    press_latch_set(&l, 0, 1241); IS(press_latch_get(&l, 1242), 0);
    /* hidden controls let go at once */
    press_latch_set(&l, 1, 1300); press_latch_clear(&l); IS(press_latch_get(&l, 1301), 0);
    puts(bad ? "press latch: FAILED" : "press latch: ok");
    return bad != 0;
}
