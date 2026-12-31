#!/usr/bin/env python3
"""reference.py against the original code of Sonic Mania.

    check_sources.py --mania <folder> [--cases N]

The folder has Player.c and Player.h of github.com/Rubberduckycooly/Sonic-Mania-Decompilation
and Collision.cpp of github.com/RSDKModding/RSDKv5-Decompilation; their functions
are compiled as they are. None of it is part of this repository: the tests of
every build use reference.py, which this script proves. Random states and
controls, every number compared.
"""
import argparse
import os
import random
import re
import subprocess
import sys
import tempfile

import reference as ref

def random_sim(rnd):
    sim = ref.Mania(rnd.random() < .3, rnd.random() < .3, rnd.random() < .2)
    px = 0x10000
    spread = rnd.choice((0.02, 0.6, 2.8, 7, 13))
    speed = lambda: rnd.choice((0, int(rnd.uniform(-spread, spread) * px), int(rnd.uniform(-spread, spread) * px)))
    sim.g, sim.vx, sim.vy = speed(), speed(), speed()
    sim.angle = rnd.choice((0, rnd.randrange(256), rnd.randrange(-0x40, 0x41) & 255))
    sim.lock = rnd.choice((0, 0, 0, rnd.randrange(31)))
    sim.left_facing = rnd.random() < .5
    kind = rnd.random()
    sim.air, sim.roll = kind < .4, .4 <= kind < .65
    if sim.air:
        sim.jumping = rnd.random() < .6
    elif kind > .92:
        sim.spin = rnd.randrange(0x90001)
        sim.g = sim.vx = sim.vy = 0
    if not sim.air and not sim.roll and sim.spin < 0 and rnd.random() < .25:
        sim.crouch = True
        sim.g = 0
    a = sim.angle
    sim.side = ref.FLOOR if sim.air or a < 0x20 or a > 0xE0 else ref.RIGHT_WALL if a < 0x60 else ref.ROOF if a < 0xA0 else ref.LEFT_WALL
    if sim.air:
        sim.angle, sim.roll = 0, False
    elif sim.roll:
        sim.lock = 0
    keys = ref.Keys(*(rnd.random() < p for p in (.35, .35, .3, .5)))
    contact = ref.Contact(rnd.random() < .7, rnd.choice((sim.angle, rnd.randrange(256))), rnd.random() < .15, rnd.random() < .15)
    return sim, keys, rnd.random() < .2, contact


# ---- Mania, compiled ----------------------------------------------------------
SHIM = r"""
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
typedef int32_t int32; typedef uint32_t uint32; typedef uint16_t uint16; typedef int bool32; typedef int StateMachine;
#define bool _Bool
#define true 1
#define false 0
#define MANIA_USE_PLUS 0
#define GAME_VERSION 0
#define VER_100 0
#define TO_FIXED(x) ((x) << 16)
enum { CMODE_FLOOR, CMODE_LWALL, CMODE_ROOF, CMODE_RWALL };
enum { FLIP_NONE, FLIP_X, FLIP_Y }; enum { SUPERSTATE_SUPER = 2 }; enum { ID_SONIC = 1, ID_TAILS, ID_KNUCKLES };
enum { ANI_JUMP = 1, ANI_OTHER, ANI_CROUCH, ANI_LOOK_UP, ANI_SPINDASH };
enum { StateMachine_None, S_AIR, S_GROUND, S_ROLL, S_CROUCH, S_LOOKUP, S_SPINDASH, S_TUBE, S_CAM };
typedef struct { int animationID, frameID, speed; } Animator;
typedef struct { int state; struct { int x, y; } lookPos, offset; int disableYOffset; } Camera;
typedef struct { int32 classID, characterID, superState, speedShoesTimer, isChibi, underwater;
  struct { int32 x, y; } position, velocity; int32 groundVel, angle, collisionMode, onGround, direction, controlLock, skidding, pushing;
  int32 topSpeed, acceleration, deceleration, airAcceleration, airDeceleration, skidSpeed, rollingFriction, rollingDeceleration, jumpStrength, jumpCap, gravityStrength;
  int32 left, right, up, down, jumpPress, jumpHold, applyJumpCap, abilityTimer, spindashCharge, timer, invertGravity, jumpOffset, jumpAbilityState, rotation, scrollDelay, aniFrames, camera_, uncurlTimer;
  int state, nextAirState, nextGroundState; Animator animator; Camera *camera; } EntityPlayer;
static struct { int32 sonicPhysicsTable[64], *tailsPhysicsTable, *knuxPhysicsTable, sfxJump, sfxRoll, sfxCharge, sfxRelease; } PlayerObj, *Player = &PlayerObj;
static struct { int autoScrollSpeed; } ZoneObj, *Zone = &ZoneObj;
static EntityPlayer P, *self = &P;
#define RSDK_THIS(x)
static int sin256[256], cos256[256];
static int Sin256(int a) { return sin256[a & 255]; } static int Cos256(int a) { return cos256[a & 255]; }
static void SetSpriteAnimation(int f, int ani, Animator* a, int force, int frame) { a->animationID = ani; }
static int PlaySfx(int s, int l, int p) { return 0; } static void StopSfx(int s) {} static void SetChannelAttributes(int c, double a, double b, double d) {}
static struct { int (*Sin256)(int), (*Cos256)(int); void (*SetSpriteAnimation)(int, int, Animator*, int, int); int (*PlaySfx)(int, int, int); void (*StopSfx)(int); void (*SetChannelAttributes)(int, double, double, double); }
  RSDK = { Sin256, Cos256, SetSpriteAnimation, PlaySfx, StopSfx, SetChannelAttributes };
#define Player_State_Air S_AIR
#define Player_State_Ground S_GROUND
#define Player_State_Roll S_ROLL
#define Player_State_Crouch S_CROUCH
#define Player_State_LookUp S_LOOKUP
#define Player_State_Spindash S_SPINDASH
#define Player_State_TubeRoll S_TUBE
#define Camera_State_FollowY S_CAM
static void Player_Gravity_True(void) {} static void Player_Gravity_False(void) {} static void Player_HandleAirRotation(void) {}
static void Player_HandleGroundRotation(void) {} static void Player_HandleGroundAnimation(void) {}
"""

DRIVER = r"""
static void spin_state(void) { F_Player_State_Spindash(); }
static void path_grip_lost(EntityPlayer* collisionEntity) { int newCollisionMode = 0, newAngle = 0; %(leave)s }
static void landed(EntityPlayer* collisionEntity) { %(land)s }
int main(void)
{
    static const int32 table[64] = { %(table)s };
    for (int i = 0; i < 64; i++) PlayerObj.sonicPhysicsTable[i] = table[i];
    PlayerObj.tailsPhysicsTable = PlayerObj.knuxPhysicsTable = PlayerObj.sonicPhysicsTable;
    for (int i = 0; i < 256; i++) {
        sin256[i] = (int32)(sinf((i / 128.0f) * 3.14159265f) * 512.0f); cos256[i] = (int32)(cosf((i / 128.0f) * 3.14159265f) * 512.0f);
        if (!(i & 63)) { static const int s[4] = { 0, 512, 0, -512 }; sin256[i] = s[i >> 6]; cos256[i] = s[(i >> 6) + 1 & 3]; }
        sin256[i] >>= 1; cos256[i] >>= 1;
    }
    int super, water, shoes, l, r, d, h, press, air, roll, spin, first, facing, ground, angle, wall, ceiling, crouch;
    while (scanf("%%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d", &super, &water, &shoes, &l, &r, &d, &h, &press,
                 &P.groundVel, &P.velocity.x, &P.velocity.y, &P.angle, &P.collisionMode, &P.controlLock, &spin,
                 &air, &roll, &P.applyJumpCap, &first, &facing, &ground, &angle, &wall, &ceiling, &crouch) == 25) {
        P.characterID = ID_SONIC; P.superState = super ? SUPERSTATE_SUPER : 0; P.underwater = water; P.speedShoesTimer = shoes;
        Player_UpdatePhysicsState(&P);
        P.left = l; P.right = r; P.down = d; P.up = 0; P.jumpHold = h; P.jumpPress = press; P.onGround = !air; P.direction = facing; P.skidding = 0; P.pushing = 0;
        P.position.x = P.position.y = 0; P.jumpOffset = 0; P.abilityTimer = spin; P.nextAirState = P.nextGroundState = 0; P.camera = 0;
        P.animator.animationID = P.applyJumpCap || roll ? ANI_JUMP : ANI_OTHER;
        P.state = air ? (first ? S_ROLL : S_AIR) : roll ? S_ROLL : spin >= 0 ? S_SPINDASH : crouch ? S_CROUCH : S_GROUND;
        P.animator.frameID = 1; P.isChibi = 0;
        switch (P.state) {
        case S_AIR: F_Player_HandleAirFriction(); if (!P.onGround) F_Player_HandleAirMovement(); break;
        case S_ROLL: F_Player_State_Roll(); break;
        case S_SPINDASH: spin_state(); break;
        case S_CROUCH: F_Player_State_Crouch(); break;
        default: F_Player_State_Ground();
        }
        const int moving_air = !P.onGround;
        int dx, dy;
        if (!moving_air) { P.velocity.x = P.groundVel * cos256[P.angle & 255] >> 8; P.velocity.y = P.groundVel * sin256[P.angle & 255] >> 8; }
        dx = P.velocity.x; dy = P.velocity.y;
        if (moving_air) {
            if (wall) P.velocity.x = 0;
            if (ground) { P.angle = angle; P.collisionMode = 0; P.onGround = 1; landed(&P); P.state = S_GROUND; }
            else if (ceiling) P.velocity.y = 0;
        } else if (ground) { if (wall) P.groundVel = 0; P.angle = angle; %(sides)s }
        else { if (wall) P.groundVel = 0; path_grip_lost(&P); }
        if (P.onGround) { P.velocity.x = P.groundVel * cos256[P.angle & 255] >> 8; P.velocity.y = P.groundVel * sin256[P.angle & 255] >> 8; }
        printf("%%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d\n", P.groundVel, P.velocity.x, P.velocity.y, P.angle, P.collisionMode, P.controlLock,
               !P.onGround, P.onGround && P.state == S_ROLL, P.state == S_SPINDASH ? P.abilityTimer : -1, dx, dy, P.state == S_CROUCH, P.direction == FLIP_X);
    }
    return 0;
}
"""


def between(text, start, end, after=0):
    i = text.index(start, after)
    return text[i:text.index(end, i)]


def build_mania(folder, where):
    player = open(os.path.join(folder, "Player.c"), encoding="utf-8").read()
    grip = open(os.path.join(folder, "Collision.cpp"), encoding="utf-8").read()
    functions = []
    for name in ("Player_UpdatePhysicsState", "Player_Action_Jump", "Player_Action_Roll", "Player_HandleGroundMovement",
                 "Player_HandleRollDeceleration", "Player_HandleAirMovement", "Player_HandleAirFriction", "Player_State_Ground",
                 "Player_State_Roll", "Player_Action_Spindash", "Player_State_Spindash", "Player_State_Crouch"):
        body = re.search(r"^(?:void|bool32) %s\(.*?^}" % name, player, re.M | re.S)[0]
        body = re.sub(r"^.*(?:EntityDust|dust->|Dust->).*\n", "", body, flags=re.M)
        if name.startswith(("Player_State", "Player_Handle")):
            body = body.replace("void %s(" % name, "static void F_%s(" % name, 1)
        functions.append(re.sub(r"\bPlayer_Handle(GroundMovement|RollDeceleration|AirMovement|AirFriction)\(\);", r"F_Player_Handle\1();", body))
    down = grip.index("::ProcessAirCollision_Down()")
    land = between(grip, "if (collisionEntity->angle > 0xA0", "        collisionEntity->velocity.x = speed;", down)
    path = grip.index("::ProcessPathGrip()")
    leave = between(grip, "collisionEntity->onGround      = false;", "if (!sensors[3].collided)", grip.index("switch (collisionEntity->collisionMode) {\n        case CMODE_FLOOR: {\n            if (sensors[0].collided", path))
    leave = leave.replace("cos256LookupTable", "cos256").replace("sin256LookupTable", "sin256")
    sides = "switch (P.collisionMode) {"
    at = path
    for mode in ("CMODE_FLOOR", "CMODE_LWALL", "CMODE_ROOF", "CMODE_RWALL"):
        at = grip.index("case %s: {" % mode, at)
        rules = re.search(r"((?:\s*if \(sensors\[0\]\.angle [^\n]*\n\s*collisionEntity->collisionMode = \w+;)+)", grip[at:])[0]
        sides += " case %s: { %s } break;" % (mode, rules.replace("sensors[0].angle", "P.angle").replace("collisionEntity->", "P."))
        at += 1
    sides += " }"
    rows = [(0x60000, 0xC00, 0x1800, 0x600, 0x8000, 0x600, 0x68000, -0x40000), (0x30000, 0x600, 0xC00, 0x300, 0x4000, 0x300, 0x38000, -0x20000),
            (0xA0000, 0x3000, 0x6000, 0x1800, 0x10000, 0x600, 0x80000, -0x40000), (0x50000, 0x1800, 0x3000, 0xC00, 0x8000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0xC00, 0x8000, 0x600, 0x68000, -0x40000), (0x60000, 0xC00, 0x1800, 0x600, 0x4000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0xC00, 0x8000, 0x600, 0x80000, -0x40000), (0x60000, 0xC00, 0x1800, 0x600, 0x4000, 0x300, 0x38000, -0x20000)]
    header = os.path.join(folder, "Player.h")
    if os.path.exists(header):          # the table itself, when it is there
        text = re.search(r"sonicPhysicsTable.*?\{(.*?)\}", open(header, encoding="utf-8").read(), re.S)[1]
        found = [int(x, 0) for x in re.findall(r"-?0x[0-9A-Fa-f]+|-?\d+", text)]
        if found != [x for r in rows for x in r]:
            sys.exit("the table of numbers of Mania is not the one of the reference")
        print("Sonic Mania: the table of numbers is the game's")
    source = SHIM + "\n".join(functions) + DRIVER % dict(land=land, leave=leave, sides=sides, table=", ".join(str(x) for r in rows for x in r))
    path = os.path.join(where, "mania.c")
    open(path, "w").write(source)
    subprocess.run([os.environ.get("CC", "cc"), "-O1", "-w", "-fwrapv", path, "-o", os.path.join(where, "mania"), "-lm"], check=True)
    return os.path.join(where, "mania")


def check_mania(folder, cases, seed):
    rnd = random.Random(seed)
    with tempfile.TemporaryDirectory() as where:
        program = build_mania(folder, where)
        todo, lines = [], []
        for _ in range(cases):
            sim, keys, pressed, contact = random_sim(rnd)
            if sim.air:
                sim.first_air = not sim.jumping and rnd.random() < .2
            if sim.air and contact.ground:
                contact = contact._replace(ceiling=False)
            todo.append((sim, keys, pressed, contact))
            lines.append(" ".join(str(int(x)) for x in (sim.super, sim.water, sim.shoes, *keys, pressed, sim.g, sim.vx, sim.vy, sim.angle, sim.side, sim.lock,
                                                        sim.spin, sim.air, sim.roll, sim.jumping, sim.first_air, sim.left_facing, *contact, sim.crouch)))
        out = subprocess.run([program], input="\n".join(lines), capture_output=True, text=True, check=True).stdout.splitlines()
    counts = {}
    for i, ((sim, keys, pressed, contact), line) in enumerate(zip(todo, out, strict=True)):
        what = "air" if sim.air else "roll" if sim.roll else "spin dash" if sim.spin >= 0 else "ground"
        before = dict(vars(sim))
        dx, dy = sim.begin(keys, pressed)
        sim.end(contact)
        want = dict(zip("g vx vy angle side lock air roll spin dx dy crouch facing".split(), map(int, line.split())))
        have = dict(g=sim.g, vx=sim.vx, vy=sim.vy, angle=sim.angle, side=sim.side, lock=sim.lock, air=int(sim.air), roll=int(sim.roll), spin=sim.spin, dx=dx, dy=dy, crouch=int(sim.crouch), facing=int(sim.left_facing))
        skip = {"g", "crouch"} if sim.air else {"crouch"} if before["crouch"] and not keys.down else set()
        if sim.air or what == "spin dash":
            skip |= {"spin"} if sim.air else set()
        if any(want[k] != have[k] for k in want if k not in skip):
            print("Sonic Mania, case %d (%s): %s %s pressed=%s %s" % (i, what, before, keys, pressed, contact))
            print("   ", {k: (want[k], have[k]) for k in want if want[k] != have[k] and k not in skip}, "(game, reference)")
            return False
        counts[what] = counts.get(what, 0) + 1
    print("Sonic Mania: %d random steps identical (%s)" % (sum(counts.values()), ", ".join("%s %d" % c for c in sorted(counts.items()))))
    return True


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--mania", required=True)
    p.add_argument("--cases", type=int, default=200000)
    p.add_argument("--seed", type=int, default=1)
    a = p.parse_args()
    return not check_mania(a.mania, a.cases, a.seed)

if __name__ == "__main__":
    sys.exit(main())
