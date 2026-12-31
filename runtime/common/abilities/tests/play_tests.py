#!/usr/bin/env python3
"""play_tests.py -- the abilities and the music option, played in the real game.

    play_tests.py --game <ps3-native> --prepared <Prepared> --keys <platform_runtime.ini>
                  [--out DIR] [--jobs N] [only ...]

The game has to be built with -DSONIC4_ABILITIES_LAB=ON: lab_hooks.cpp presses the
buttons and writes what the player does on every simulation step. Each run boots
the game without a window, on a copy of the state folder, and plays several cases
one after the other; the checks read the trace. Nothing here moves Sonic by itself
except `pos` and `speed`, used to bring him to where a case begins.
"""
import argparse
import concurrent.futures
import csv
import os
import shutil
import subprocess
import sys

JUMP, SQUARE = 0x4000, 0x8000                       # Cross, Square
UP, LEFT, RIGHT, SUPER = 0x0010, 0x0080, 0x0020, 0x1000     # Super: Triangle
STAND, WALK, ROLL, FALL, JUMPING, DAMAGE = 0, 1, 10, 16, 17, 22
HOMING = (18, 19, 20, 21)                           # and the dash without a target
SPRING, THROWN, ON_SLOPE = 29, 46, 47               # what the stages do with him
SEEN = 220                                          # steps until the camera has brought a far object to life
LANDS = 59                                          # steps of a full jump at the home of Casino Street
SLOPE = (1688, 1756)                                # over a pinball slope: the jump button shoots him off it
PREPARE = 71                                        # ours, guest_hooks.cpp
FEET_WALK, FEET_RUN, FEET_DASH, BALL_ROLL, BALL_JUMP = 19, 21, 22, 27, 39
BOTH = {"SONIC4_DROP_DASH": "square", "SONIC4_PEEL_OUT": "1"}
ON_JUMP = {"SONIC4_DROP_DASH": "jump", "SONIC4_PEEL_OUT": "1"}

class Trace:
    def __init__(self, path):
        self.rows = []
        with open(path) as f:
            for r in csv.DictReader(f):
                if r["flip"] is None:
                    break
                hexed = ("move", "disp", "flags", "hit", "music", "bgm")
                self.rows.append({k: int(v, 16) if k in hexed else v if k == "hash" else float(v) for k, v in r.items()})

    def __getitem__(self, step):
        return self.rows[step]

    def span(self, a, b):
        return self.rows[a:b]


class Run:
    """One boot of the game: an act, options, and cases one after the other."""
    def __init__(self, name, stage, env, home, first=70):
        self.name, self.stage, self.env, self.home = name, stage, env, home
        self.lines, self.cases, self.now = [], [], first

    def do(self, step, *command):
        self.lines.append((step, " ".join(str(c) for c in command)))

    def case(self, name, length, setup, check, at=None, face="r", settle=40):
        """`setup(t)` returns commands; t is the step on which the case begins."""
        x, y = at or self.home
        for offset in (0, 2):
            self.do(self.now + offset, "pos", x, y)
            self.do(self.now + offset, "speed", 0)
        self.do(self.now + 3, "face", face)
        t = self.now + settle
        for command in setup(t):
            self.do(*command)
        self.cases.append((name, t, check))
        self.now = t + length

    def script(self):
        self.do(self.now, "quit")
        return "\n".join("%d %s" % line for line in sorted(self.lines, key=lambda l: l[0])) + "\n"


def check(condition, text):
    if not condition:
        raise AssertionError(text)


near = lambda a, b, e: abs(a - b) <= e


# ---- What each case must show ------------------------------------------------

def impulse(tr, a, b):
    """The step on which a charged Drop Dash takes off."""
    return next((r for p, r in zip(tr.span(a, b), tr.span(a + 1, b + 1)) if p["drop"] >= 20 and r["seq"] == ROLL and r["drop"] == 0), None)


def launch(tr, a, b):
    """The step on which a Peel Out takes off."""
    return next((r for p, r in zip(tr.span(a, b), tr.span(a + 1, b + 1)) if p["seq"] == PREPARE and r["seq"] == WALK and r["ground"]), None)


def dashes(direction, low, high, within=(60, 100)):
    """Charges as a ball that turns faster and faster, lands and takes off rolling."""
    def test(t, tr):
        go = impulse(tr, t, t + within[1] + 5)
        check(go, "no impulse")
        check(low <= go["ground"] * direction <= high, "speed %.2f" % go["ground"])
        check(go["act"] == BALL_ROLL, "act %d on the ground" % go["act"])
        charging = [r for r in tr.span(t, int(go["step"])) if r["drop"]]
        check(all(r["act"] == BALL_JUMP for r in charging if 1 < r["drop"] < 20), "not the ball of the jump")
        ready = [r for r in charging if r["drop"] > 20]
        check(all(r["act"] == BALL_ROLL for r in ready), "not the turning ball")
        turns = [b["frame"] - a["frame"] for a, b in zip(ready, ready[1:]) if b["frame"] > a["frame"]]
        check(len(turns) < 8 or turns[-1] > turns[0] * 1.2, "the ball does not speed up: %.1f to %.1f" % (turns[0], turns[-1]))
    return test


def no_dash(t, tr, length=150):
    rows = tr.span(t, t + length)
    check(not impulse(tr, t, t + length - 1), "dashed")
    check(rows[-1]["drop"] == 0, "still charging")


def stands_after(t, tr, length=150):
    no_dash(t, tr, length)
    check(tr[t + length - 1]["ground"] == 0, "moves")


def launches(direction, low, high, after):
    def test(t, tr):
        go = launch(tr, t, t + after + 8)
        check(go, "no launch")
        check(low <= go["ground"] * direction <= high, "speed %.2f" % go["ground"])
        check(near(go["step"] - t, after, 3), "left after %d steps" % (go["step"] - t))
        still = [r for r in tr.span(t, int(go["step"])) if r["seq"] == PREPARE]
        check(all(r["ground"] == 0 for r in still), "slid while preparing")
        check(len({r["x"] for r in still}) == 1, "moved while preparing")
        # As in Sonic CD: the feet walk, run and then draw the figure eight.
        feet = [r["act"] for r in still]
        check(feet == sorted(feet), "the feet went back: %s" % feet)
        check(set(feet) <= {FEET_WALK, FEET_RUN, FEET_DASH}, "other animations: %s" % set(feet))
        check(after < 32 or feet[-1] == FEET_DASH, "never drew the figure eight")
        leaving = tr[int(go["step"]) + 4]["act"]
        check(leaving == FEET_DASH or (high < 8.9 and leaving == FEET_RUN), "act %d after leaving" % leaving)
    return test


def no_launch(t, tr, length=100):
    check(not launch(tr, t, t + length - 1), "launched")
    check(tr[t + length - 1]["seq"] != PREPARE and tr[t + length - 1]["peel"] == 0, "still preparing")


def attacks(t, tr, a, b):
    check(any(r["seq"] in HOMING for r in tr.span(t + a, t + b)), "no homing attack")


def peel(t, steps):
    """Look up, press the jump button, keep looking up for this many steps."""
    return [(t - 8, "hold", UP, 8 + steps), (t, "hold", JUMP, 3)]


jump = lambda t, hold=20: (t, "hold", JUMP, hold)
turn_left = lambda t: (t - 12, "hold", LEFT, 3)


def casino(name, env, super_sonic=False):
    """Casino Street 1: a long floor and, at its end, a quarter pipe up to the vertical."""
    r = Run(name, 4, env, (560, 2098), first=250 if super_sonic else 70)
    if super_sonic:
        for c in ((70, "emeralds"), (70, "rings", 90), (80, "hold", JUMP, 20), (95, "hold", SUPER, 4)):
            r.do(*c)
    n = dict(drop=(11.4, 12.3), left=(11.4, 12.3), fast=(12.0, 13.1), peel=(14.8, 15.1), least=(8.9, 9.1)) if super_sonic else \
        dict(drop=(7.6, 8.1), left=(7.6, 8.1), fast=(9.9, 10.8), peel=(11.8, 12.1), least=(5.9, 6.1))
    air = 100 if super_sonic else 80

    r.case("drop dash: hold until landing", 150, lambda t: [jump(t), (t + 10, "hold", SQUARE, 110)], dashes(1, *n["drop"], (60, air + 20)))
    r.case("drop dash: to the left", 150, lambda t: [turn_left(t), jump(t), (t + 10, "hold", SQUARE, 110)], dashes(-1, *n["left"], (60, air + 20)), at=(900, 2098))
    r.case("drop dash: let go in the air", 170, lambda t: [jump(t), (t + 10, "hold", SQUARE, 40)], lambda t, tr: stands_after(t, tr, 170))

    def fast(t, tr):
        dashes(1, *n["fast"], (40, air + 20))(t, tr)
    r.case("drop dash: already fast", 150, lambda t: [(t - 1, "speed", 10), jump(t, 8), (t + 6, "hold", SQUARE, 110), (t - 2, "hold", RIGHT, 150)], fast, at=(330, 2098))
    r.case("peel out: full charge", 90, lambda t: peel(t, 50), launches(1, *n["peel"], 50), at=(420, 2098))
    r.case("peel out: least charge", 80, lambda t: peel(t, 16), launches(1, *n["least"], 16), at=(420, 2098))
    r.case("peel out: to the left", 90, lambda t: [turn_left(t), *peel(t, 50)], launches(-1, *n["peel"], 50), at=(900, 2098))

    def pipe(t, tr):
        rows = tr.span(t, t + 110)          # then the act takes him elsewhere
        check(min(x["y"] for x in rows) < 2098 - 200, "did not climb")
        check(max(x["x"] for x in rows) < 1274, "went through the pipe: x %.1f" % max(x["x"] for x in rows))
        check(max(x["y"] for x in rows) < 2100, "fell through the floor")
        check(any(abs(x["angle"]) > 65536 * 70 / 360 for x in rows if x["move"] & 1), "never ran on the wall")
    r.case("peel out: into the quarter pipe", 260, lambda t: peel(t, 40), pipe, at=(960, 2098))

    if super_sonic:
        def drains(t, tr):
            a, b = tr[t], tr[t + 239]
            check(b["flags"] & 0x4000, "no longer Super Sonic")
            check(3 <= a["rings"] - b["rings"] <= 5, "rings %d -> %d" % (a["rings"], b["rings"]))
        r.case("super sonic: rings go on being spent while preparing", 240, lambda t: peel(t, 110), drains, at=(420, 2098))
        return r

    r.case("drop dash: too short a charge", 170, lambda t: [jump(t), (t + 62, "hold", SQUARE, 60)], lambda t, tr: stands_after(t, tr, 170))

    def hurt(t, tr):
        check(any(x["seq"] == DAMAGE for x in tr.span(t, t + 60)), "was not hurt")
        no_dash(t, tr, 200)
        check(tr[t + 60]["drop"] == 0, "went on charging")
    r.case("drop dash: hurt while charging", 200, lambda t: [(t, "rings", 10), jump(t), (t + 8, "hold", SQUARE, 150), (t + 40, "hurt")], hurt)

    def jumps(t, tr):
        check(max(x["drop"] for x in tr.span(t, t + 40)) > 10, "never charged")
        check(tr[t + 44]["drop"] == 0, "went on charging")
        no_dash(t, tr, 170)
    r.case("drop dash: the jump button takes over", 170, lambda t: [jump(t), (t + 10, "hold", SQUARE, 150), (t + 40, "hold", JUMP, 5)], jumps)
    r.case("drop dash: held from before a fall does nothing", 170,
           lambda t: [(t - 10, "hold", SQUARE, 170), (t, "pos", 560, 1960)], lambda t, tr: no_dash(t, tr, 170))
    r.case("drop dash: pressed during a fall", 150, lambda t: [(t, "pos", 560, 1930), (t + 6, "hold", SQUARE, 100)], dashes(1, 7.6, 8.1, (30, 90)))

    def ramp(t, tr):
        dashes(1, 4.0, 12.1, (20, 90))(t, tr)
        go = impulse(tr, t, t + 95)
        check(go["angle"] != 0, "landed on flat ground")
        check(min(x["y"] for x in tr.span(int(go["step"]), int(go["step"]) + 60)) < go["y"] - 15, "did not climb")
    r.case("drop dash: landing on a steep ramp", 190, lambda t: [(t, "pos", 1238, 1930), (t + 4, "hold", SQUARE, 110)], ramp)

    r.case("peel out: too short", 100, lambda t: peel(t, 8),
           lambda t, tr: (no_launch(t, tr), check(tr[t + 99]["x"] == tr[t]["x"], "moved")))
    r.case("peel out: held for long it waits, no faster", 220, lambda t: peel(t, 160), launches(1, 11.8, 12.1, 160), at=(420, 2098))
    r.case("peel out: part of the charge", 80, lambda t: peel(t, 25), launches(1, 9.0, 9.8, 25), at=(420, 2098))

    r.case("peel out: the jump button again changes nothing", 90, lambda t: [*peel(t, 50), (t + 25, "hold", JUMP, 5)], launches(1, 11.8, 12.1, 50), at=(420, 2098))

    def leaps(t, tr):
        no_launch(t, tr, 120)
        check(any(x["seq"] == JUMPING for x in tr.span(t, t + 40)), "did not jump")
        check(not any(x["seq"] == PREPARE for x in tr.span(t, t + 120)), "prepared")
    r.case("jumping without looking up is still a jump", 120, lambda t: [jump(t)], leaps)
    r.case("jumping while running with up held is still a jump", 120, lambda t: [(t - 20, "hold", RIGHT | UP, 60), jump(t)], leaps)

    def struck(t, tr):
        check(tr[t + 60]["rings"] < 10 and tr[t + 60]["blink"] > 0, "no ring lost")
        no_launch(t, tr, 200)
        check(any(x["seq"] == DAMAGE for x in tr.span(t, t + 40)), "was not hurt")
    r.case("peel out: hurt while preparing", 200, lambda t: [(t, "rings", 10), *peel(t, 60), (t + 25, "hurt")], struck)

    def strikes(t, tr):
        attacks(t, tr, 25, 40)
        no_dash(t, tr, 120)
    r.case("homing attack: where it always was", 120, lambda t: [jump(t), (t + 28, "hold", JUMP, 4)], strikes)
    r.do(r.now, "rings", 90)
    r.do(r.now, "emeralds")
    r.case("super sonic: not by Square", 60, lambda t: [(t, "hold", SQUARE, 4)], lambda t, tr: check(not tr[t + 50]["flags"] & 0x4000, "transformed"))
    return r


def swapped(env):
    """Drop Dash on the jump button, homing attack on Square."""
    r = Run("drop dash on the jump button", 4, env, (560, 2098))
    again = lambda t, steps: [jump(t, 14), (t + 20, "hold", JUMP, steps)]
    r.case("pressed again in the air", 150, lambda t: again(t, 100), dashes(1, 7.6, 8.1))
    r.case("let go in the air", 170, lambda t: again(t, 30), lambda t, tr: stands_after(t, tr, 170))

    def once(t, tr):
        check(all(x["drop"] == 0 for x in tr.span(t, t + 150)), "charged")
        stands_after(t, tr)
    r.case("one long press is only a jump", 150, lambda t: [jump(t, 120)], once)

    def strikes(t, tr):
        attacks(t, tr, 25, 40)
        no_dash(t, tr, 120)
    r.case("homing attack on Square", 120, lambda t: [jump(t), (t + 28, "hold", SQUARE, 4)], strikes)

    def takes_over(t, tr):
        check(tr[t + 40]["drop"] > 10, "never charged")
        attacks(t, tr, 42, 55)
        no_dash(t, tr, 170)
    r.case("homing attack while charging", 170, lambda t: [*again(t, 120), (t + 45, "hold", SQUARE, 4)], takes_over)
    r.case("no homing attack on the jump button", 150, lambda t: again(t, 4),
           lambda t, tr: check(not any(x["seq"] in HOMING for x in tr.span(t, t + 100)), "attacked"))
    r.case("peel out", 90, lambda t: peel(t, 50), launches(1, 11.8, 12.1, 50), at=(420, 2098))

    def landing(t, tr):
        rows = tr.span(t, t + 110)
        check(not any(x["seq"] in HOMING for x in rows), "attacked")
        jumps = sum(a["seq"] != JUMPING and b["seq"] == JUMPING for a, b in zip(rows, rows[1:]))
        check(jumps == 2 or any(x["drop"] for x in rows), "the press was lost")
    for i in range(-2, 3):      # the step on which he lands is one of these
        r.case("pressed as he lands, step %d" % i, 110, lambda t, i=i: [jump(t), (t + LANDS + i, "hold", JUMP, 8)], landing)

    def thrown(t, tr):
        rows = tr.span(t, t + 200)
        check(any(a["seq"] == ON_SLOPE and b["seq"] == THROWN for a, b in zip(rows, rows[1:])), "was not shot")
        check(not any(x["seq"] in HOMING for x in rows), "the jump button attacked")
        check(all(x["drop"] == 0 for x in tr.span(t, t + 148)), "the press that shot him charged")
        check(max(x["drop"] for x in rows) > 20, "never charged")
        check(all(x["hit"] & 4 for x in rows if x["drop"] > 1), "a ball that does not attack")
    x, y = SLOPE
    r.case("shot from a pinball slope", 230, lambda t: [(t, "hold", JUMP, 3), *[(t + i, *c) for i in range(4, 80) for c in (("pos", x, y), ("fall", 0))],
                                                        (t + 120, "hold", JUMP, 20), (t + 150, "hold", JUMP, 45)], thrown)
    return r


def springs(env):
    """Casino Street 1: a spring under him while he charges."""
    r = Run("springs", 4, env, (560, 2098))

    def sprung(t, tr):
        rows = tr.span(t, t + SEEN + 90)
        start = next((i for i in range(1, len(rows)) if rows[i - 1]["drop"] and rows[i]["seq"] == SPRING and rows[i]["vy"] < -5), None)
        check(start is not None, "missed the spring")
        after = [x for x in rows[start + 1:] if x["drop"]]
        check(len(after) > 30 and after[-1]["drop"] > 20, "the charge did not go on")
        check(all(x["hit"] & 4 for x in after), "a ball that does not attack")
        check(all(x["act"] in (BALL_JUMP, BALL_ROLL) for x in after), "not a ball")
    held = lambda t, n: [(t + i, *c) for i in range(n) for c in (("pos", 3952, 1560), ("fall", 0))]
    for name, press in (("early in the charge", 20), ("late in the charge", 5)):
        r.case("through a spring, " + name, 320, lambda t, press=press: [*held(t, SEEN), (t + SEEN + press, "hold", SQUARE, 100 - press)], sprung)
    return r


def gear(env):
    """Mad Gear 1: a 27 degree slope and walls."""
    r = Run("slopes and walls", 12, env, (800, 2640))
    r.case("peel out: up the slope", 60, lambda t: peel(t, 40), launches(1, 11.8, 12.1, 40), settle=60)
    r.case("peel out: down the slope", 60, lambda t: [turn_left(t), *peel(t, 40)], launches(-1, 11.8, 12.1, 40), settle=60)

    def wall(t, tr):
        rows = tr.span(t, t + 160)
        check(launch(tr, t, t + 159), "no launch")
        check(max(x["x"] for x in rows) < 1273, "went through the wall")
        check(rows[-1]["ground"] == 0, "did not settle")
    r.case("peel out: into a wall", 160, lambda t: peel(t, 40), wall, at=(1010, 2610))

    def drop_wall(t, tr):
        rows = tr.span(t, t + 200)
        check(impulse(tr, t, t + 199), "no impulse")
        check(max(x["x"] for x in rows) < 1273, "went through the wall")
    r.case("drop dash: beside a wall", 200, lambda t: [jump(t), (t + 10, "hold", SQUARE, 110)], drop_wall, at=(1130, 2610))

    def slope(t, tr):       # landing uphill pulls him back first, so less than on the flat
        dashes(1, 4.0, 8.1, (30, 100))(t, tr)
        go = impulse(tr, t, t + 100)
        check(go["angle"] != 0, "landed on flat ground")
    r.case("drop dash: on the slope", 120, lambda t: [jump(t), (t + 10, "hold", SQUARE, 110)], slope, settle=60)
    return r


def loop(env):
    """Splash Hill 3: a loop, floor at 3186, top at 3061."""
    r = Run("loop", 2, env, (1990, 3180))

    def round_it(takes_off):
        def test(t, tr):
            rows = tr.span(t, t + 240)
            check(takes_off(tr, t, t + 239), "no impulse")
            check(any(x["move"] & 1 and abs(x["angle"]) > 65536 * 150 / 360 for x in rows), "never ran upside down")
            top = next(i for i, x in enumerate(rows) if x["move"] & 1 and abs(x["angle"]) > 65536 * 150 / 360)
            check(rows[top + 20]["y"] > 3100 and rows[top + 20]["move"] & 1, "did not come down the other side")
        return test
    r.case("peel out: round a loop", 260, lambda t: [turn_left(t), *peel(t, 40), (t + 41, "hold", LEFT, 60)], round_it(launch), settle=60)
    r.case("drop dash: round a loop, arriving fast", 260, lambda t: [turn_left(t), (t - 2, "hold", LEFT, 200), (t - 1, "speed", -9), jump(t, 8), (t + 2, "hold", SQUARE, 110)],
           round_it(impulse), at=(1990, 3180), settle=60)
    return r


def hill(env):
    """Splash Hill 1: an enemy on the road."""
    r = Run("enemies and the start of the act", 0, env, (800, 1522), first=70)
    r.do(1, "hold", UP | SQUARE, 50)

    def intro(t, tr):
        check(all(x["peel"] == 0 and x["drop"] == 0 for x in tr.span(0, 55)), "started before the act did")

    def rammed(t, tr):
        check(any(x["seq"] == DAMAGE for x in tr.span(t, t + 90)), "the enemy did nothing")
        check(tr[t + 100]["rings"] < 30, "no ring lost")
        check(tr[t + 199]["seq"] != PREPARE and tr[t + 199]["peel"] == 0, "still preparing")
    r.case("nothing while the act begins", 5, lambda t: [], intro)

    def bowls(t, tr):
        dashes(1, 7.6, 8.1)(t, tr)
        rows = tr.span(t, t + 170)
        check(not any(x["seq"] == DAMAGE for x in rows), "was hurt")
        check(max(x["x"] for x in rows) > 1000, "never reached the enemy")
    r.case("drop dash: rolls through an enemy", 170, lambda t: [(t, "rings", 30), jump(t), (t + 10, "hold", SQUARE, 110)], bowls, at=(730, 1522))
    r2 = Run("enemies, running", 0, env, (800, 1522), first=70)
    r2.case("peel out: running into an enemy hurts", 200, lambda t: [(t, "rings", 30), *peel(t, 40)], rammed, at=(860, 1522))
    return [r, r2]


def switched(env):
    """The settings menu turns the abilities on and off during the act."""
    r = Run("menu: on and off in the act", 4, env, (560, 2098))
    ours = lambda tr, a, b: [x for x in tr.span(a, b) if x["drop"] or x["peel"] or x["seq"] >= PREPARE]
    r.case("off: looking up and jumping is a jump", 120, lambda t: peel(t, 50),
           lambda t, tr: (check(not ours(tr, t, t + 120), "prepared"), check(any(x["seq"] == JUMPING for x in tr.span(t, t + 20)), "did not jump")))
    r.case("turned on: works at once", 90, lambda t: [(t - 15, "on"), *peel(t, 50)], launches(1, 11.8, 12.1, 50), at=(420, 2098))

    def left(t, tr):
        check(ours(tr, t, t + 25), "never prepared")
        check(not ours(tr, t + 30, t + 200), "stuck")
        check(tr[t + 199]["seq"] < 8 and tr[t + 199]["ground"] == 0, "does not stand")
    r.case("turned off while preparing the peel out", 200, lambda t: [*peel(t, 100), (t + 25, "off")], left)

    def dropped(t, tr):
        check(tr[t + 33]["drop"] >= 20, "never charged")
        check(not ours(tr, t + 40, t + 150), "stuck")
        check(tr[t + 40]["act"] == BALL_JUMP, "not the ball of the jump")
    r.case("turned off while charging the drop dash", 150, lambda t: [(t - 5, "on"), jump(t), (t + 8, "hold", SQUARE, 140), (t + 35, "off")], dropped)
    return r


def arms(env):
    """The run with the arms behind, and the original one."""
    r = Run("arms behind", 4, env, (420, 2098))
    behind = lambda x: x["arms"] == 1 and x["left"] > 1.5 and x["right"] > 1.5

    def smooth(t, tr, length):
        rows = tr.span(t, t + length)
        for a, b in zip(rows, rows[1:]):
            check(abs(b["arms"] - a["arms"]) < 0.11 or (b["arms"] == 0 and b["act"] not in range(FEET_WALK, FEET_DASH + 1)),
                  "a jump of the arms at step %d: %.1f to %.1f" % (b["step"], a["arms"], b["arms"]))

    def top(t, tr):
        smooth(t, tr, 88)
        rows = tr.span(t, t + 88)
        check(all(x["arms"] == 0 for x in rows if x["act"] < FEET_DASH), "before the figure eight")
        check(all(behind(x) for x in tr.span(t + 55, t + 75)), "not behind at top speed")
    r.case("peel out", 90, lambda t: [(t - 20, "arms", 1), *peel(t, 50)], top)
    r.case("peel out: to the left", 90, lambda t: [turn_left(t), *peel(t, 50)], top, at=(900, 2098))

    def slower(t, tr):
        rows = [x for x in tr.span(t, t + 15) if x["act"] in (FEET_WALK, FEET_WALK + 1, FEET_RUN)]
        check(rows and all(x["arms"] == 0 for x in rows), "behind below top speed")
    r.case("a slower run is the original one", 60, lambda t: [(t, "speed", 5), (t, "hold", RIGHT, 20)], slower)

    def leaps(t, tr):
        smooth(t, tr, 100)
        rows = tr.span(t + 52, t + 100)
        ball = next(i for i, x in enumerate(rows) if x["act"] == BALL_JUMP)
        check(all(x["arms"] == 0 for x in rows[ball + 6:ball + 25]), "still behind in the ball")
    r.case("a jump out of it", 110, lambda t: [*peel(t, 40), (t + 55, "hold", JUMP, 12)], leaps)

    def struck(t, tr):
        smooth(t, tr, 100)
        check(all(x["arms"] == 0 for x in tr.span(t + 72, t + 95)), "still behind when hurt")
    r.case("hurt out of it", 200, lambda t: [(t, "rings", 10), *peel(t, 40), (t + 55, "hurt")], struck)

    def every(t, tr):
        smooth(t, tr, 60)
        rows = tr.span(t, t + 60)
        check(any(behind(x) and x["act"] == FEET_RUN for x in rows), "not behind in the run")
    r.case("always: any run", 80, lambda t: [(t - 5, "arms", 2), (t, "speed", 5), (t, "hold", RIGHT, 50)], every)
    r.case("turned off in the act: the original run", 90, lambda t: [(t - 5, "arms", 0), *peel(t, 50)],
           lambda t, tr: check(all(x["arms"] == 0 for x in tr.span(t, t + 88)), "arms behind"))
    return r


def arms_super(env):
    """Super Sonic keeps his own run."""
    r = Run("arms, super sonic", 4, env, (330, 2098), first=250)
    for c in ((70, "emeralds"), (70, "rings", 90), (80, "hold", JUMP, 20), (95, "hold", SUPER, 4)):
        r.do(*c)

    def own(t, tr):
        rows = tr.span(t, t + 60)
        check(rows[0]["flags"] & 0x4000, "not Super Sonic")
        check(any(x["act"] == FEET_DASH for x in rows), "never at top speed")
        check(all(x["arms"] == 0 for x in rows), "arms behind")
    r.case("his own animation", 80, lambda t: [(t, "speed", 9), (t, "hold", RIGHT, 60)], own)
    return r


def music(name, env, kept):
    """Becoming Super Sonic and running out of rings, with the music flags of the game."""
    r = Run(name, 4, env, (560, 2098), first=420)
    for c in ((70, "emeralds"), (70, "rings", 60), (80, "hold", JUMP, 20), (95, "hold", SUPER, 4), (300, "rings", 2)):
        r.do(*c)

    def test(t, tr):
        check(tr[260]["flags"] & 0x4000, "did not become Super Sonic")
        during = tr[260]["music"]
        if kept:
            check(all(not x["music"] & 0x42 for x in tr.rows), "the stage music was silenced")
        else:
            check(during & 2 and during & 0x40, "the special theme did not start: %X" % during)
        back = tr[t + 90]
        check(not back["flags"] & 0x4000, "still Super Sonic")
        check(not back["music"] & 0x42, "the stage music did not come back: %X" % back["music"])
    r.case("super sonic, and back", 100, lambda t: [], test)
    return r


def untouched(name, env):
    """Two minutes of play that never use the abilities: the trace is compared."""
    r = Run(name, 0, env, (0, 0))
    r.do(5, "rings", 90)
    r.do(100, "hold", RIGHT, 2300)
    for i in range(140, 2300, 70):
        r.do(i, "hold", JUMP, 22)
    for i in range(1000, 2200, 400):
        r.do(i, "hold", LEFT, 60)
    r.now = 2400
    return r


def runs():
    keep = dict(BOTH, SONIC4_SUPER_MUSIC="stage")
    return [casino("casino", BOTH), casino("casino, super sonic", keep, True), swapped(ON_JUMP), springs(BOTH), gear(BOTH), loop(BOTH), *hill(BOTH),
            music("music: special theme", BOTH, False), music("music: keep stage", {"SONIC4_SUPER_MUSIC": "stage"}, True),
            switched({}), arms({"SONIC4_PEEL_OUT": "1"}), arms_super({"SONIC4_RUN_STYLE": "always"}),
            untouched("original", {}), untouched("abilities on, unused", keep),
            untouched("arms behind, always", {"SONIC4_RUN_STYLE": "always"})]


def play(run, args):
    folder = os.path.join(args.out, "".join(c if c.isalnum() else "_" for c in run.name))
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    state = os.path.join(folder, "state")
    shutil.copytree(os.path.join(args.state or os.path.join(args.prepared, "state")), state)
    with open(os.path.join(folder, "script.txt"), "w") as f:
        f.write(run.script())
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SONIC4_", "PS3", "PAD_"))}
    env.update({
        "PS3_VERBOSE": "0", "PS3_PRIO_START": "1", "PS3_VIDEO_RES": "720p", "PS3RECOMP_GRAPHICS_BACKEND": "vulkan",
        "PS3_VFS_ROOT": os.path.join(args.prepared, "runtime_disc_root"), "PS3_HDD0_ROOT": state + "/dev_hdd0",
        "PS3_HDD1_ROOT": state + "/dev_hdd1", "PS3_GAMEDATA_ROOT": state + "/gamedata", "PS3RECOMP_KEYS_FILE": args.keys,
        "PS3RECOMP_ENG_FEEDBACK_PER_PASS": "1", "PS3RECOMP_GCM_PPU_PUT_KICK": "1", "PS3RECOMP_VK_GUEST_PROGRAMS": "1",
        "PS3RECOMP_VK_WIDTH": "320", "PS3RECOMP_VK_HEIGHT": "180", "PS3RECOMP_VK_SHADER_MODE": "async",
        "PS3RECOMP_VK_PIPELINE_CACHE": "off", "SDL_AUDIODRIVER": "dummy", "SDL_VIDEODRIVER": "dummy",
        "SONIC4_LAB_STAGE": str(run.stage), "SONIC4_LAB_SCRIPT": folder + "/script.txt", "SONIC4_LAB_TRACE": folder + "/trace.csv"})
    env.update({"PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE" + n: "1" for n in ("S", "10", "9", "5", "7")})
    env.update(run.env)
    with open(os.path.join(folder, "log.txt"), "w") as log:
        try:
            code = subprocess.run([args.game, os.path.join(args.prepared, "self/EU_Retail.ELF")], cwd=state, env=env,
                                  stdout=log, stderr=subprocess.STDOUT, timeout=args.limit).returncode
        except subprocess.TimeoutExpired:
            code = "stopped after %d s" % args.limit
    shutil.rmtree(state, ignore_errors=True)
    trace = os.path.join(folder, "trace.csv")
    return code, Trace(trace) if os.path.exists(trace) else None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--game", required=True)
    p.add_argument("--prepared", required=True)
    p.add_argument("--keys", required=True)
    p.add_argument("--state", help="state folder to copy instead of the one in --prepared")
    p.add_argument("--out", default="ability_play")
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--limit", type=int, default=240, help="seconds before a run is stopped")
    p.add_argument("only", nargs="*", help="names, or parts of names, of runs")
    args = p.parse_args()
    for name in ("game", "prepared", "keys", "state", "out"):
        if getattr(args, name):
            setattr(args, name, os.path.abspath(os.path.expanduser(getattr(args, name))))
    chosen = [r for r in runs() if not args.only or any(o in r.name for o in args.only)]
    failed, traces = 0, {}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for run, (code, trace) in zip(chosen, pool.map(lambda r: play(r, args), chosen)):
            traces[run.name] = trace
            print("== %s (act %d): %s steps, exit %s" % (run.name, run.stage, len(trace.rows) if trace else 0, code))
            if code != 0:
                failed += 1
            for name, t, test in run.cases:
                try:
                    check(trace, "the act never began")
                    test(t, trace)
                    print("   ok    %s" % name)
                except (AssertionError, IndexError) as e:
                    failed += 1
                    print("   FAIL  %s, step %d: %s" % (name, t, e))
            sys.stdout.flush()
    a = traces.get("original")
    for name, what in (("abilities on, unused", "unused abilities change nothing"), ("arms behind, always", "the arms change nothing but the look")):
        b = traces.get(name)
        if not a or not b:
            continue
        same = min(len(a.rows), len(b.rows))
        different = next((i for i in range(same) if a[i]["hash"] != b[i]["hash"]), None)
        failed += different is not None
        print("== %s: %s" % (what,
            "ok, %d steps identical" % same if different is None else "FAIL, first different step %d" % different))
    print("%s" % ("all passed" if not failed else "%d failed" % failed))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
