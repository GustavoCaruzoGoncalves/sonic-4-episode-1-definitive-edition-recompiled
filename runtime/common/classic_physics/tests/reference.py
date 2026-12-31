"""One step of Sonic as Sonic Mania computes it, written separately from
classic_rules.h so that the two can be compared. Whole numbers only, 1/65536 pixel.

    sim = Mania()
    dx, dy = sim.begin(keys, pressed)       # controls, speeds and the move of this step
    sim.end(contact)                        # what the ground did to him

check_sources.py compares it with the functions of the game itself.
"""
import math
from collections import namedtuple

Keys = namedtuple("Keys", "left right down held")
Contact = namedtuple("Contact", "ground angle wall ceiling")

SPIN_NONE = -1
FLOOR, LEFT_WALL, ROOF, RIGHT_WALL = range(4)
MANIA_SINE = [int(512 * math.sin(math.pi * i / 128)) >> 1 if i % 128 else 0 for i in range(256)]


class Mania:
    ROWS = [(0x60000, 0xC00, 0x1800, 0x8000, 0x600, 0x68000, -0x40000), (0x30000, 0x600, 0xC00, 0x4000, 0x300, 0x38000, -0x20000),
            (0xA0000, 0x3000, 0x6000, 0x10000, 0x600, 0x80000, -0x40000), (0x50000, 0x1800, 0x3000, 0x8000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0x8000, 0x600, 0x68000, -0x40000), (0x60000, 0xC00, 0x1800, 0x4000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0x8000, 0x600, 0x80000, -0x40000), (0x60000, 0xC00, 0x1800, 0x4000, 0x300, 0x38000, -0x20000)]

    # The same rules with other numbers: top, acceleration, in the air, braking, rolling friction, jump, cut to.
    ADAPTED = [(0x90000, 0xC00, 0x1800, 0x8000, 0x600, 0x68000, -0x40000), (0x60000, 0x600, 0xC00, 0x4000, 0x300, 0x40000, -0x20000),
               (0xF0000, 0x3000, 0x6000, 0x10000, 0x600, 0x80000, -0x40000), (0xA0000, 0x1800, 0x3000, 0x8000, 0x300, 0x40000, -0x20000),
               (0xC0000, 0x1800, 0x3000, 0x8000, 0x600, 0x68000, -0x40000), (0x80000, 0xC00, 0x1800, 0x4000, 0x300, 0x40000, -0x20000),
               (0xF0000, 0x3000, 0x6000, 0x10000, 0x600, 0x80000, -0x40000), (0xA0000, 0x1800, 0x3000, 0x8000, 0x300, 0x40000, -0x20000)]

    def __init__(self, super_=False, water=False, shoes=False, adapted=False):
        self.adapted = adapted
        self.g = self.vx = self.vy = 0
        self.air = self.roll = self.jumping = False
        self.first_air = False      # the step after rolling off an edge
        self.side = FLOOR
        self.lock = 0
        self.angle = 0
        self.spin = SPIN_NONE
        self.left_facing = False
        self.crouch = False         # until the animation of getting up ends, which is the caller's to say
        self.look_up = False        # the same, while up is held
        self.configure(super_, water, shoes)

    def configure(self, super_, water, shoes):
        self.super, self.water, self.shoes = super_, water, shoes
        row = (1 if water else 0) + (2 if super_ else 0) + (4 if shoes else 0)
        self.top, self.acc, self.air_acc, self.skid, self.roll_fric, self.power, self.cap = (self.ADAPTED if self.adapted else self.ROWS)[row]
        self.slow = self.acc >> (1 if shoes else 2 if super_ else 0)
        if self.adapted:
            self.slow = 0xC00 if water else 0x1800
        self.spin_base = 0xB0000 if super_ else 0x90000 if self.adapted else 0x80000
        self.gravity = 0x1000 if water else 0x3800

    def sin(self, a):
        return MANIA_SINE[a & 255]

    def cos(self, a):
        return MANIA_SINE[(a + 64) & 255]

    def follow(self):
        self.vx = (self.g * self.cos(self.angle)) >> 8
        self.vy = (self.g * self.sin(self.angle)) >> 8

    def begin(self, keys, pressed):
        if self.air:
            if self.first_air:
                self.first_air = False
            else:
                self.air_friction(keys)
            self.air_movement(keys)
        elif self.roll:
            self.roll_deceleration(keys)
            if self.air:            # it already falls on this step, and does not jump
                self.vy += self.gravity
            elif pressed:
                self.jump()
        elif self.spin != SPIN_NONE:
            self.spindash(keys, pressed)
        else:
            if self.crouch or self.look_up:
                keys = keys._replace(left=False, right=False)
            crouched = self.crouch
            self.ground_movement(keys)
            if crouched:
                if pressed and keys.down and self.air:
                    pass            # it let go of the wall or ceiling, and falls
                elif pressed and keys.down:
                    self.start_spindash()
                elif pressed:
                    self.jump()
            elif pressed:
                self.jump()
            elif not self.air and not self.g and keys.down and not self.look_up and self.side == FLOOR and not 0x20 <= self.angle <= 0xE0:
                self.crouch = True
            elif not self.air and self.g and abs(self.g) >= 0x8800 and keys.down and not keys.left and not keys.right:
                self.roll = True
        if not self.air:
            self.follow()
        return self.vx, self.vy

    def start_spindash(self):
        self.spin, self.crouch = 0, False

    def spindash(self, keys, pressed):
        self.spin = min(self.spin + 0x20000, 0x90000) if pressed else self.spin - (self.spin >> 5)
        if keys.down:
            return
        speed = ((self.spin >> 1) & 0x7FFF8000) + self.spin_base
        self.g = -speed if self.left_facing else speed
        self.roll, self.spin = True, SPIN_NONE

    def jump(self):
        force, s, c = self.gravity + self.power, self.sin(self.angle), self.cos(self.angle)
        self.vx = (self.g * c + force * s) >> 8
        self.vy = (self.g * s - force * c) >> 8
        self.angle, self.side, self.lock = 0, FLOOR, 0
        self.air = self.jumping = True
        self.crouch = self.look_up = False
        self.roll = self.first_air = False

    def let_go(self):
        self.follow()
        self.air, self.angle, self.side = True, 0, FLOOR
        self.jumping = self.crouch = False

    def ground_movement(self, keys):
        a, slope = self.angle, self.sin(self.angle) * 32
        if self.lock > 0:
            self.lock -= 1
            self.g += slope
        else:
            if keys.left:
                if self.side == FLOOR and self.g > 0x40000:
                    self.left_facing = False      # he skids
                if self.g > -self.top:
                    if self.g <= 0:
                        self.g -= self.acc
                    else:
                        self.g = -self.skid if self.g < self.skid else self.g - self.skid
                if self.g <= 0:
                    self.left_facing = True
            if keys.right:
                if self.side == FLOOR and self.g < -0x40000:
                    self.left_facing = True      # he skids
                if self.g < self.top:
                    if self.g >= 0:
                        self.g += self.acc
                    else:
                        self.g = self.skid if self.g > -self.skid else self.g + self.skid
                if self.g >= 0:
                    self.left_facing = False
            if keys.left or keys.right:
                self.g += slope
                if keys.right:
                    if not keys.left and 0xC0 < a < 0xE4 and -0x20000 < self.g < 0x28000:
                        self.lock = 30
                elif 0x1C < a < 0x40 and -0x28000 < self.g < 0x20000:
                    self.lock = 30
            else:
                self.g = min(self.g + self.slow, 0) if self.g <= 0 else max(self.g - self.slow, 0)
                if not -0x2000 <= self.g <= 0x2000:
                    self.g += slope
                if (0xC0 < a < 0xE4 or 0x1C < a < 0x40) and abs(self.g) < 0x10000:
                    self.lock = 30
        if self.side != FLOOR and 0x40 <= a <= 0xC0 and abs(self.g) < 0x20000:
            self.let_go()

    def roll_deceleration(self, keys):
        was, s = self.g, self.sin(self.angle)
        if keys.right and self.g < 0:
            self.g = min(self.g + 0x2000, 0) if self.adapted else self.g + 0x2000
        if keys.left and self.g > 0:
            self.g = max(self.g - 0x2000, 0) if self.adapted else self.g - 0x2000
        if self.g < 0:
            self.g = max(self.g + self.roll_fric + ((0x1400 if s >= 0 else 0x5000) * s >> 8), -0x120000)
        elif self.g > 0:
            self.g = min(self.g - self.roll_fric + ((0x1400 if s <= 0 else 0x5000) * s >> 8), 0x120000)
        else:
            self.g += 0x5000 * s >> 8
        if self.side == FLOOR:
            if (self.g >= 0 and was <= 0) or (self.g <= 0 and was >= 0):
                self.g, self.roll = 0, False
        elif 0x40 <= self.angle <= 0xC0 and abs(self.g) < 0x20000:
            self.let_go()
            self.roll = False

    def air_friction(self, keys):
        if -0x40000 < self.vy < 0 and not self.adapted:
            self.vx -= self.vx >> 5
        if keys.left:
            self.vx -= self.air_acc if self.vx > -self.top else 0
            self.left_facing = True
        if keys.right:
            self.vx += self.air_acc if self.vx < self.top else 0
            self.left_facing = False

    def air_movement(self, keys):
        self.vy += self.gravity
        if self.vy < self.cap and self.jumping and not keys.held:
            if not self.adapted:
                self.vx -= self.vx >> 5
            self.vy = self.cap

    def end(self, contact):
        if self.air:
            if contact.wall:
                self.vx = 0
            if contact.ground:
                self.land(contact.angle)
            elif contact.ceiling:
                self.vy = 0
            return
        if contact.ground:
            if contact.wall:
                self.g = 0
            self.angle = contact.angle
            self.change_side()
            self.follow()
            return
        if contact.wall:
            self.g = 0
        self.follow()
        self.vy = max(-0x100000, min(0x100000, self.vy))
        self.air, self.side, self.angle = True, FLOOR, 0
        self.first_air, self.roll, self.jumping = self.roll, False, False
        self.spin = SPIN_NONE

    def change_side(self):
        a = self.angle
        if self.side == FLOOR:
            if 0x80 < a < 0xDE:
                self.side = LEFT_WALL
            if 0x22 < a < 0x80:
                self.side = RIGHT_WALL
        elif self.side == LEFT_WALL:
            self.side = FLOOR if a > 0xE2 else ROOF if a < 0x9E else LEFT_WALL
        elif self.side == ROOF:
            self.side = LEFT_WALL if a > 0xA2 else RIGHT_WALL if a < 0x5E else ROOF
        else:
            self.side = FLOOR if a < 0x1E else ROOF if a > 0x62 else RIGHT_WALL

    def land(self, a):
        self.angle, self.side = a, FLOOR
        if 0xA0 < a < 0xDE:
            self.side = LEFT_WALL
        if 0x22 < a < 0x60:
            self.side = RIGHT_WALL
        x, y = self.vx, self.vy
        half = y >> 1
        if a < 0x80:
            speed = x if a < 0x10 else (y if abs(x) <= abs(y) else x) if a >= 0x20 else (half if abs(x) <= abs(half) else x)
        elif a > 0xF0:
            speed = x
        elif a <= 0xE0:
            speed = -y if abs(x) <= abs(y) else x
        else:
            speed = -half if abs(x) <= abs(half) else x
        self.g = max(-0x180000, min(0x180000, speed))
        self.follow()
        self.air = self.roll = self.jumping = self.first_air = False

    def surface(self, entering):
        if entering:
            if self.side == FLOOR:
                self.g >>= 1
            self.vx >>= 1
            self.vy >>= 2
        else:
            if self.vy >= -0x40000:
                self.vy *= 2
            self.vy = max(self.vy, -0x100000)
