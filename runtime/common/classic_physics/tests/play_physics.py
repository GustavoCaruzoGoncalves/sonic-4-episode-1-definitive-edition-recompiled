#!/usr/bin/env python3
"""Plays the real game with each profile and compares it, step by step, with
reference.py running free beside it.

    play_physics.py --game <ps3-native, a lab build> --prepared <folder> --keys <platform_runtime.ini>
                    [--out DIR] [--jobs N] [names...]

The reference gets the controls and what the ground did (its angle, a wall, a
ceiling); speeds and movement it works out on its own from the first step on. It
takes a speed from the game only where something that is no part of the classics
gave him one (a spring, the homing attack, a respawn), and those are counted.
Same options and files as abilities/tests/play_tests.py, which runs the game.
"""
import argparse
import concurrent.futures
import csv
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "abilities", "tests")]
import play_tests                               # noqa: E402
import reference as ref                         # noqa: E402

UP, RIGHT, DOWN, LEFT = 0x10, 0x20, 0x40, 0x80
TRIANGLE, JUMP = 0x1000, 0x4000
WALK, ROLL, SPIN, AIR, THROWN, RELEASE, JUMPS = range(1, 8)
NAMES = {WALK: "ground", ROLL: "roll", SPIN: "spin dash charge", AIR: "air", THROWN: "air after a spring", RELEASE: "spin dash release", JUMPS: "jump"}
PROFILE = {1: "megadrive", 2: "mania"}


class Result:
    def __init__(self):
        self.steps, self.worst, self.wrong, self.taken, self.first, self.odd_angles = {}, {}, {}, 0, None, 0

    def note(self, what, row, worst, detail):
        self.steps[what] = self.steps.get(what, 0) + 1
        self.worst[what] = max(self.worst.get(what, 0), worst)
        if worst:
            self.wrong[what] = self.wrong.get(what, 0) + 1
            if self.first is None:
                self.first = "step %s: %s %s" % (row["step"], what, detail)


def compare(path):
    """The largest difference of each situation, in 1/4096 pixel (per step)."""
    out, sim, water, rest, last = Result(), None, None, [0, 0], None
    for text in csv.DictReader(open(path)):
        try:
            row = {k: int(v) for k, v in text.items()}
        except (TypeError, ValueError):
            break                               # the last line of a run that was stopped
        mania, kind = row["profile"] == 2, row["kind"]
        inward = (lambda v: v * 16) if mania else (lambda v: v >> 4)
        outward = (lambda v: v >> 4) if mania else (lambda v: v * 16)
        cls = ref.PROFILES[row["profile"]]
        if not isinstance(sim, cls):
            sim, water, rest = cls(), None, [0, 0]
        keys = ref.Keys(*(bool(row["keys"] >> i & 1) for i in range(4)))
        pressed = bool(row["push"])
        if water is not None and water != row["water"] and not row["taken"]:
            sim.surface(bool(row["water"]))
            sim.shoes_lost = True
        if not row["shoes"]:
            sim.shoes_lost = False
        water = row["water"]
        sim.configure(bool(row["super"]), bool(water), bool(row["shoes"]) and (mania or not getattr(sim, "shoes_lost", False)))
        ground = kind in (WALK, ROLL, SPIN, RELEASE) or (kind == JUMPS and row["had_ground"])
        angle = row["angle0"] >> 8
        out.odd_angles += bool(row["angle1"] & 0xFF) and bool(row["ground"])
        if row["taken"] or last is None or last != row["step"] - 1:
            out.taken += 1
            known = last is not None and last == row["step"] - 1        # then only what the game changed
            if known and ground == (not sim.air):
                if ground and kind not in (JUMPS, RELEASE):
                    sim.g = inward(row["g0"])
                    sim.vx, sim.vy = (sim.cos(sim.angle) * sim.g) >> 8, (sim.sin(sim.angle) * sim.g) >> 8
                elif not ground:
                    sim.vx = inward(row["x0"]) if row["taken"] & 2 else sim.vx
                    sim.vy = inward(row["y0"]) if row["taken"] & 4 else sim.vy
            elif ground:
                sim.g = inward(row["g0"]) if kind not in (JUMPS, RELEASE) else sim.g
                sim.angle, sim.air = angle, False
                sim.vx, sim.vy = (sim.cos(angle) * sim.g) >> 8, (sim.sin(angle) * sim.g) >> 8
                sim.roll = kind == ROLL
                if mania:
                    sim.side = ref.FLOOR
                    sim.change_side()
            else:
                sim.vx, sim.vy, sim.air = inward(row["x0"]), inward(row["y0"]), True
                sim.jumping, sim.roll_jump, sim.roll = row["seq1"] == 17, False, False
                if mania:
                    sim.first_air = False
                    sim.side = ref.FLOOR
        last = row["step"]
        if kind == THROWN:                      # he steers; how high he goes is the game's
            sim.air, sim.vy = True, inward(row["y0"])
            sim.jumping = sim.roll_jump = False
            (sim.air_friction if mania else sim.change_direction)(keys)
            sim.vx = 0 if row["wall"] else sim.vx
            want, have = (outward(sim.vx),), (row["vx"],)
            if row["ground"]:                   # its landing is a classic one; the fall came from the game
                last = None
                continue
            sim.vy = inward(row["vy"])
            last = row["step"]
            out.note(NAMES[kind], row, abs(want[0] - have[0]), "speed %s, not %s" % (have, want))
            continue
        if mania:                               # how long he takes to get up is an animation
            sim.look_up = row["seq1"] in (3, 4)
            sim.crouch = sim.crouch and (row["seq1"] in (6, 7, 8) or pressed)
        state = ("air" if sim.air else "roll" if sim.roll else "spin" if sim.spin >= 0 else "walk")
        charging = sim.spin >= 0
        expected = {WALK: "walk", ROLL: "roll", SPIN: "spin", AIR: "air", RELEASE: "spin"}.get(kind, state)
        dx, dy = sim.begin(keys, pressed and kind != AIR)
        if sim.spin >= 0 and not charging:
            state = "spin"                      # the press that begins the charge
        if mania:
            dx, dy = dx + rest[0], dy + rest[1]
            rest = [dx & 15, dy & 15]
        if kind != JUMPS or mania:
            sim.end(ref.Contact(bool(row["ground"]), row["angle1"] >> 8, bool(row["wall"]), bool(row["ceiling"])))
        want = [outward(dx), outward(dy)]
        have = [row["dx"] - row["carry_x"], row["dy"] - row["carry_y"]]     # without the platform or wind he is on
        if sim.air:
            want += [outward(sim.vx), outward(sim.vy)]
            have += [row["vx"], row["vy"]]
        else:
            want.append(outward(sim.g))
            have.append(row["g"])
        worst = max(abs(a - b) for a, b in zip(want, have))
        if state != expected or sim.air == bool(row["ground"]):
            worst = max(worst, 1)
        out.note(NAMES[kind] if row["ground"] or not ground or kind == JUMPS else "leaving the ground", row, worst,
                 "%s, not %s; the reference was in %s, lock %d; %s" % (have, want, state, sim.lock, row))
        if row["ground"] and kind == AIR:
            out.note("landing", row, abs(want[-1] - have[-1]), "%s, not %s; %s" % (have, want, row))
    return out


def moves(name, stage, env, at, moves_, settle=30):
    run = play_tests.Run(name, stage, env, at)
    for m in moves_:
        run.do(*m)
    run.now = max(m[0] + (m[3] if m[1] == "hold" else 0) for m in moves_) + settle
    return run


def flat():
    """Everything he does on level ground: 60 steps still at the end of each."""
    t, out = 60, []
    for keys in ((RIGHT, 150), (LEFT, 220), (RIGHT, 40), (LEFT, 90), (RIGHT | LEFT, 60)):
        out.append((t, "hold", *keys))
        t += keys[1]
    t += 200
    for held in (2, 8, 14, 20, 40):                     # jumps, let go early and late, steered both ways
        out += [(t, "hold", RIGHT, 40), (t + 30, "hold", JUMP, held), (t + 50, "hold", LEFT, 30), (t + 95, "hold", LEFT, 40), (t + 120, "hold", JUMP, held)]
        t += 230
    for presses in (1, 2, 5, 9):                        # spin dashes, with a jump out of the last ones
        out += [(t, "hold", DOWN, 30 + 8 * presses)] + [(t + 12 + 8 * i, "hold", JUMP, 3) for i in range(presses)]
        if presses > 2:
            out += [(t + 60 + 8 * presses, "hold", JUMP, 20), (t + 70 + 8 * presses, "hold", LEFT, 20)]
        t += 330
        out += [(t - 60, "pos", 560, 2098)]
    out += [(t, "hold", RIGHT, 100), (t + 100, "hold", DOWN, 200), (t + 150, "hold", LEFT, 30)]     # rolls, brakes the ball
    return out


def wander(stage, seed, steps, first=100, bias=RIGHT):
    """A player who presses anything, mostly forward."""
    rnd, t, out = random.Random(seed), first, []
    while t < steps:
        n = rnd.randrange(8, 90)
        side = rnd.choices((bias, bias ^ (LEFT | RIGHT), 0), (6, 2, 2))[0]
        out.append((t, "hold", side | (DOWN if rnd.random() < .25 else 0), n))
        if rnd.random() < .5:
            out.append((t + rnd.randrange(n), "hold", JUMP, rnd.randrange(2, 30)))
        if rnd.random() < .12:
            out += [(t + n, "hold", DOWN, 45)] + [(t + n + 12 + 8 * i, "hold", JUMP, 3) for i in range(rnd.randrange(1, 5))]
            n += 50
        t += n
    return sorted(out, key=lambda m: m[0])


def runs():
    out = []
    for p, name in PROFILE.items():
        env = {"SONIC4_PHYSICS": name}
        become = [(20, "emeralds"), (20, "rings", 900), (30, "hold", JUMP, 20), (45, "hold", TRIANGLE, 4)]
        out.append(moves(name + ": level ground", 4, env, (560, 2098), flat()))
        out.append(moves(name + ": super", 4, env, (560, 2098), become + [(m[0] + 260, *m[1:]) for m in flat()]))
        out.append(moves(name + ": speed shoes", 4, env, (560, 2098), [(20, "shoes", 5000)] + flat()))
        out.append(moves(name + ": slopes", 12, env, (800, 2640), wander(12, 3, 2000)))
        out.append(moves(name + ": loop", 2, env, (1990, 3180), [(60, "hold", LEFT, 300), (420, "pos", 1990, 3180), (430, "hold", DOWN, 80), *[(445 + 8 * i, "hold", JUMP, 3) for i in range(6)],
                                                                 (700, "pos", 1990, 3180), *[(m[0] + 700, *m[1:]) for m in wander(2, 5, 1300, 20, LEFT)]]))
        for stage in (0, 1, 5, 8, 9, 10, 13):
            out.append(moves("%s: act %d" % (name, stage), stage, env, (0, 0), [(5, "rings", 90)] + wander(stage, 40 + stage, 2300)))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for n in ("--game", "--prepared", "--keys"):
        p.add_argument(n, required=True)
    p.add_argument("--state")
    p.add_argument("--out", default="physics_play")
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--limit", type=int, default=240)
    p.add_argument("only", nargs="*")
    args = p.parse_args()
    for name in ("game", "prepared", "keys", "state", "out"):
        if getattr(args, name):
            setattr(args, name, os.path.abspath(os.path.expanduser(getattr(args, name))))
    chosen = [r for r in runs() if not args.only or any(o in r.name for o in args.only)]
    total, bad = {}, 0

    def play(run):
        file = os.path.join(args.out, "".join(c if c.isalnum() else "_" for c in run.name) + ".physics.csv")
        os.makedirs(args.out, exist_ok=True)
        run.env = dict(run.env, SONIC4_LAB_PHYSICS=file)
        code, trace = play_tests.play(run, args)
        return code, trace, file
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for run, (code, trace, file) in zip(chosen, pool.map(play, chosen)):
            r = compare(file) if os.path.exists(file) else Result()
            steps, wrong = sum(r.steps.values()), sum(r.wrong.values())
            bad += wrong or code != 0 or not steps
            print("%-26s exit %s, %5d steps compared, %d different, %d speeds from the game, reached x=%d"
                  % (run.name, code, steps, wrong, r.taken, trace[-1]["x"] if trace and trace.rows else -1))
            if r.first:
                print("      first difference, " + r.first)
            if r.odd_angles:
                print("      %d steps on an angle finer than the classics have" % r.odd_angles)
            for k, n in r.steps.items():
                t = total.setdefault((run.name.split(":")[0], k), [0, 0, 0])
                t[0] += n
                t[1] += r.wrong.get(k, 0)
                t[2] = max(t[2], r.worst[k])
            sys.stdout.flush()
    print("\n%-11s %-20s %8s %10s %s" % ("profile", "situation", "steps", "different", "largest difference (px/step)"))
    for (profile, k), (n, w, worst) in sorted(total.items()):
        print("%-11s %-20s %8d %10d %g" % (profile, k, n, w, worst / 4096))
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
