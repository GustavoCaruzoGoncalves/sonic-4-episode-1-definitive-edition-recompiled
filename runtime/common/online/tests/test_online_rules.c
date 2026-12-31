/* Results by the game's own record rules, and the board numbers. */
#include "online_ranking.h"
#include <stdio.h>

static int failed;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

int main(void)
{
    s4on_result r;
    online_act_end e = { .stage_id = 0, .mode = 0, .score = 12345, .frames = 3000,
                         .base = 2345, .ring_bonus = 5000, .time_bonus = 5000, .super_sonic = 1, .tag = 2 };
    CHECK(online_result_of(&e, &r) && r.stage == 0 && r.metric == 1 && r.value == 12340);
    CHECK(r.time_frames == 3000 && r.super_sonic && r.has_parts && r.tag == 2);
    e.score = 9;
    CHECK(online_result_of(&e, &r) && r.value == 0);
    e.score = 0xFFFFFFFFu;
    CHECK(online_result_of(&e, &r) && r.value == 999999990u);
    e.mode = 1;
    CHECK(online_result_of(&e, &r) && r.metric == 0 && r.value == 3000);
    e.frames = 36000;
    CHECK(!online_result_of(&e, &r));
    e.frames = 100; e.stage_id = 19;
    CHECK(online_result_of(&e, &r) && r.stage == 16);
    e.stage_id = 21;
    CHECK(!online_result_of(&e, &r));
    e.cleared = 1;
    CHECK(online_result_of(&e, &r) && r.stage == 17 && !r.super_sonic);
    e.stage_id = 27; e.mode = 0;
    CHECK(online_result_of(&e, &r) && r.stage == 23 && r.metric == 1 && !r.has_parts);
    e.stage_id = 28;
    CHECK(!online_result_of(&e, &r));
    e.stage_id = 0; e.mode = 2;
    CHECK(!online_result_of(&e, &r));

    const char* file = "test_unranked.txt";
    const s4on_result one = { .stage = 3, .metric = 1, .value = 50000 };
    s4on_result other = one;
    remove(file);
    CHECK(!online_kept_out(file, &one));
    online_keep_out(file, &one);
    online_keep_out(file, &one);
    CHECK(online_kept_out(file, &one));
    other.value = 50010; CHECK(!online_kept_out(file, &other));
    other = one; other.metric = 0; CHECK(!online_kept_out(file, &other));
    other = one; other.stage = 4; CHECK(!online_kept_out(file, &other));
    online_keep_out(file, &other);
    CHECK(online_kept_out(file, &one) && online_kept_out(file, &other));
    remove(file);
    CHECK(online_board(0, 1, &r) && r.stage == 0 && r.metric == 0 && r.super_sonic);
    CHECK(online_board(4, 1, &r) && r.metric == 1 && !r.super_sonic);
    CHECK(online_board(101, 0, &r) && r.stage == 16 && r.metric == 1 && r.super_sonic);
    CHECK(online_board(102, 0, &r) && r.stage == 17 && r.metric == 0);
    CHECK(online_board(115, 0, &r) && r.stage == 23 && r.metric == 1);
    CHECK(!online_board(116, 0, &r));
    if (!failed) printf("online rules: ok\n");
    return failed;
}
