/* Bench only: takes a replay straight to the final boss of the last stage.
 *
 * Include in rsx_count_backend.c after s_steps, s_held, s_marks, s_mark, s_marks_count, vm_base and guest_s32, and
 * call lab_goto() after __real_sonic4_uw_000C2E6C(ctx, original) while a recording is being played.
 *
 *   LAB_GOTO=FROM,TO,X,Y  at step FROM of the recording the player is held at X,Y until the view has come
 *                         (3 pixels a step, so about 3055 steps); then the recording goes on from step TO
 *   LAB_PATH=FILE         "step x y" of the view in a real game: the player is led along it to its last line, so that
 *                         he sets off what loads the boss on the way
 *   LAB_GOD=1             invincible and 50 rings from then on
 *   LAB_RESTART=STEP      at the end of the path he falls out of the stage; the recording goes on with the stage that
 *                         begins at STEP, from the checkpoint, as played: nothing is held or protected from then on
 *   LAB_KILL=STEP         from STEP of the recording on the boss has 1 life left (of 33), so the next hit is the last
 * For boss1.rec: LAB_GOTO=7050,20700,11640,1865 LAB_PATH=path.txt LAB_GOD=1; the fight is steps 22500 on. */
#include <math.h>
extern int ps3_native_guest_range_backed(u32, u32);
static u32 lab_be(u32 a) { u32 v; memcpy(&v, vm_base + a, 4); return __builtin_bswap32(v); }
static void lab_put(u32 a, u32 v) { v = __builtin_bswap32(v); memcpy(vm_base + a, &v, 4); }
static void lab_at(u32 who, int x, int y)
{
    lab_put(who + 0x68, (u32)x << 12); lab_put(who + 0x6C, (u32)y << 12);
    lab_put(who + 0xB0, 0); lab_put(who + 0xB4, 0); lab_put(who + 0xE0, 0);
}
static void lab_goto(void)
{
    static int on = -1, from, to, x, y, god, there, i, n, ps[600], px[600], py[600];
    static u32 who; static unsigned since; static int restart;
    if (on < 0) {
        const char *e = getenv("LAB_GOTO"), *p = getenv("LAB_PATH");
        on = e && sscanf(e, "%d,%d,%d,%d", &from, &to, &x, &y) == 4; god = getenv("LAB_GOD") != NULL; restart = getenv("LAB_RESTART") ? atoi(getenv("LAB_RESTART")) : 0;
        FILE* f = on && p ? fopen(p, "r") : NULL;
        while (f && n < 600 && fscanf(f, "%d %d %d", &ps[n], &px[n], &py[n]) == 3) ++n;
        if (f) fclose(f);
    }
    if (!on) return;
    if (on == 3) {                          /* LAB_RESTART: let go; he falls out of the stage and it begins again at the checkpoint, */
        if (s_steps - s_held >= (unsigned)restart) { fprintf(stderr, "[goto] begun again after %u steps\n", s_steps - since); on = 0; return; }   /* where the recording waits */
        if (s_steps - since < 10) lab_at(who, x, y + 4000);
        return;
    }
    const int cx = guest_s32(0x003C4EA8 + 0x5C) >> 12, cy = guest_s32(0x003C4EA8 + 0x60) >> 12;
    if (on == 1) {
        if (s_steps - s_held < (unsigned)from) return;
        for (u32 a = 0x003C0780; a < 0x00466780 && !who; a += 4) {      /* the player: the object near the view with a player's fields */
            const u32 w = lab_be(a);
            if (w < 0x00470000u || w >= 0x40000000u || (w & 15)) continue;
            if (!ps3_native_guest_range_backed(w, 0x1800)) continue;
            const int qx = (int)lab_be(w + 0x68) >> 12, qy = (int)lab_be(w + 0x6C) >> 12;
            if (abs(qx - cx) < 700 && abs(qy - cy) < 500 && !vm_base[w + 0x1660] && !vm_base[w + 0x1661] && lab_be(w + 0x166C) < 71 && lab_be(w + 0x168C)) who = w;
        }
        fprintf(stderr, "[goto] player %08X view %d,%d\n", who, cx, cy);
        if (!who) { on = 0; return; }
        while (s_mark < s_marks_count && s_marks[s_mark] <= (unsigned)to) ++s_mark;
        since = s_steps; on = 2;
    }
    if (!there) {
        lab_at(who, x, y); s_held = s_steps - (unsigned)to;
        if ((abs(x - cx - 213) < 230 && abs(y - cy - 120) < 160 && s_steps - since > 60) || s_steps - since > 5400) { there = 1; fprintf(stderr, "[goto] there after %u steps\n", s_steps - since); }
    } else if (n) {
        const int s = (int)(s_steps - s_held);
        while (i + 1 < n && ps[i + 1] <= s) ++i;
        if (restart && s > ps[n - 1] + 60) {
            x = px[n - 1] + 213; y = py[n - 1] + 120; since = s_steps; on = 3;
            lab_put(who + 0x1778, 0); vm_base[who + 0x176B] = 0;
            fprintf(stderr, "[goto] restart from view %d,%d\n", cx, cy);
            return;
        }
        if (i + 1 < n && s >= ps[0]) { const int d = ps[i + 1] - ps[i], k = s - ps[i]; lab_at(who, px[i] + (px[i + 1] - px[i]) * k / d + 213, py[i] + (py[i + 1] - py[i]) * k / d + 120); }
    }
    static int kill = -1; if (kill < 0) { const char* e = getenv("LAB_KILL"); kill = e ? atoi(e) : 0; }
    if (kill && there && s_steps - s_held >= (unsigned)kill) {
        const u32 life = who + 0x4C80, left = lab_be(life);      /* 1B6AFEC0 with the player at 1B6AB240 */
        fprintf(stderr, "[goto] boss life %u at step %u\n", left, s_steps - s_held);
        if (left > 1 && left <= 33) lab_put(life, 1);
        kill = 0;
    }
    if (god) { lab_put(who + 0x1778, 600); vm_base[who + 0x176A] = 0; vm_base[who + 0x176B] = 50; }
}
