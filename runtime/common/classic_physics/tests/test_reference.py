#!/usr/bin/env python3
"""classic_rules.h against reference.py: the same random states and controls go
through both, and every number has to be the same.

    test_reference.py <test_classic_physics> [steps]
"""
import random
import subprocess
import sys

import reference as ref


def cases(count, seed=4):
    rnd = random.Random(seed)
    for _ in range(count):
        sim = ref.Mania(rnd.random() < .3, rnd.random() < .3, rnd.random() < .2, rnd.random() < .5)
        px = 0x10000
        spread = rnd.choice((0.02, 0.6, 2.8, 7, 20))

        def speed():
            return rnd.choice((0, int(rnd.uniform(-spread, spread) * px), int(rnd.uniform(-spread, spread) * px)))
        sim.g, sim.vx, sim.vy = speed(), speed(), speed()
        sim.angle = rnd.randrange(256)
        sim.lock = rnd.choice((0, 0, rnd.randrange(31)))
        sim.side = rnd.randrange(4)
        yield sim, ref.Keys(*(rnd.random() < p for p in (.35, .35, .3, .5))), rnd


def main():
    program, count = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 60000
    lines, wanted = [], []
    for sim, keys, rnd in cases(count):
        op = rnd.choice(("walk", "roll", "air", "jump", "land", "spin", "release", "water", "side", "leave"))
        pressed, rolling = rnd.random() < .5, rnd.random() < .5
        sim.jumping = rnd.random() < .6
        if op in ("walk", "roll", "jump") and not sim.side and 0x40 <= sim.angle <= 0xC0:
            sim.side = 1                        # those angles are never the floor
        if op == "air":
            sim.first_air = rnd.random() < .2
        if op in ("spin", "release"):
            sim.spin = rnd.randrange(0x90001)
        if op == "land" and rnd.random() < .2:
            sim.vx = 0                          # and a wall on the way
        lines.append(" ".join(str(int(x)) for x in (
            sim.g, sim.vx, sim.vy, sim.angle, sim.side, sim.lock, max(sim.spin, 0), rolling, sim.jumping,
            sim.first_air)))
        lines[-1] = "%s %d %d %d %d %d %d " % (op, sim.adapted, sim.super, sim.water, sim.shoes,
                                              keys.left | keys.right << 1 | keys.down << 2 | keys.held << 3, pressed) + lines[-1]
        before, moved, fields = lines[-1], None, "g vx vy angle lock"
        change = 0
        if op in ("walk", "roll"):
            sim.roll = op == "roll"
            moved = sim.begin(keys, False)
            change = 3 if sim.air else 1 if op == "walk" and sim.roll else 2 if op == "roll" and not sim.roll else 0
        elif op == "jump":
            sim.roll = rolling
            if rolling:
                moved = sim.begin(keys, True)
            else:                               # a jump always follows, even as he lets go
                sim.ground_movement(keys)
                sim.jump()
                moved = (sim.vx, sim.vy)
            fields = "g vx vy"
        elif op == "air":
            sim.air = True
            moved = sim.begin(keys, False)
            fields = "g vx vy"
        elif op == "land":
            sim.air = True
            sim.land(sim.angle)
        elif op == "side":
            sim.change_side()
        elif op == "leave":
            sim.vy = max(-0x100000, min(0x100000, sim.vy))
            sim.side = 0
        elif op == "spin":
            sim.spindash(ref.Keys(False, False, True, False), pressed)
            fields = "spin"
        elif op == "release":
            sim.left_facing = False
            sim.g = ((sim.spin >> 1) & 0x7FFF8000) + sim.spin_base
            fields = "g"
        elif op == "water":
            sim.surface(pressed)
            fields = "g vx vy"
        if op not in ("spin", "release", "water", "air"):
            fields += " side"
        want = {f: getattr(sim, f) for f in fields.split()}
        want["change"] = change
        if moved is not None:
            want["dx"], want["dy"] = moved
        wanted.append((before, want))
    out = subprocess.run([program, "batch"], input="\n".join(lines) + "\n", capture_output=True, text=True, check=True).stdout.splitlines()
    if len(out) != len(wanted):
        sys.exit("%d answers for %d steps" % (len(out), len(wanted)))
    wrong, kinds = 0, {}
    for line, (before, want) in zip(out, wanted):
        have = dict(zip("change g vx vy dx dy angle side lock spin".split(), map(int, line.split())))
        kinds[before.split()[0]] = kinds.get(before.split()[0], 0) + 1
        bad = {k: (v, have[k]) for k, v in want.items() if int(v) != have[k]}
        if bad:
            wrong += 1
            if wrong <= 5:
                print("%s\n    (reference, rules): %s" % (before, bad))
    print("%d random steps, %d different (%s)" % (len(out), wrong, ", ".join("%s %d" % k for k in sorted(kinds.items()))))
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
