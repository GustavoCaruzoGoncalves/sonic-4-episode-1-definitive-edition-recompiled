"""One step of Sonic as the classic games compute it, written separately from
classic_rules.h so that the two can be compared. Whole numbers only.

    sim = MegaDrive()                       # or Mania()
    dx, dy = sim.begin(keys, pressed)       # controls, speeds and the move of this step
    sim.end(contact)                        # what the ground did to him

`MegaDrive` follows the order of the routines of Sonic 3 & Knuckles and counts in
1/256 pixel; `Mania` follows its own and counts in 1/65536. Both were written from
reading those games' code; they have not been run against it.
"""
import math
from collections import namedtuple

Keys = namedtuple("Keys", "left right down held")
Contact = namedtuple("Contact", "ground angle wall ceiling")

SPIN_NONE = -1


def signed8(a):
    return a - 256 if a & 0x80 else a


def md_sine_table():
    out = [int(256 * math.sin(math.pi * i / 128)) if i % 128 else 0 for i in range(256)]
    out[147] = out[237] = -117
    return out


MD_SINE = md_sine_table()
MANIA_SINE = [int(512 * math.sin(math.pi * i / 128)) >> 1 if i % 128 else 0 for i in range(256)]
ARCTAN = [int(math.atan(i / 256) * 128 / math.pi + 0.5) for i in range(257)]


class Sim:
    unit = 1

    def __init__(self, super_=False, water=False, shoes=False):
        self.g = self.vx = self.vy = 0
        self.air = self.roll = self.roll_jump = self.jumping = False
        self.lock = 0
        self.angle = 0
        self.spin = SPIN_NONE
        self.left_facing = False
        self.crouch = False         # Mania: until the animation of getting up ends, which is the caller's to say
        self.look_up = False        # Mania: the same, while up is held
        self.configure(super_, water, shoes)

    def configure(self, super_, water, shoes):
        self.super, self.water, self.shoes = super_, water, shoes


class MegaDrive(Sim):
    unit = 16               # of the 1/4096 pixel of the PS3 game

    def configure(self, super_, water, shoes):
        super().configure(super_, water, shoes)
        top, acc, dec = (0xA00, 0x30, 0x100) if super_ else (0x600, 0xC, 0x80)
        if shoes and not water:
            top, acc, dec = 0xC00, 0x18, 0x80
        if water:
            top, acc, dec = (0x500, 0x18, 0x80) if super_ else (0x300, 6, 0x40)
        self.top, self.acc, self.dec = top, acc, dec

    def sin(self, a):
        return MD_SINE[a & 255]

    def cos(self, a):
        return MD_SINE[(a + 64) & 255]

    def begin(self, keys, pressed):
        x, y = 0, 0
        if self.air:
            self.jump_height(keys)
            self.change_direction(keys)
            x, y = self.vx, self.vy
            self.vy += 0x10 if self.water else 0x38
        elif self.roll:
            if pressed:
                self.jump()
                return 0, 0
            self.roll_repel()
            self.roll_speed(keys)
            x, y = self.vx, self.vy
        else:
            if self.spin != SPIN_NONE:
                self.spindash(keys, pressed)
                return 0, 0
            if pressed:
                (self.start_spindash if self.crouch else self.jump)()
                return 0, 0
            self.slope_resist()
            self.move(keys)
            if keys.down and not keys.left and not keys.right and abs(self.g) >= 0x100:
                self.roll = True
            self.crouch = keys.down and not keys.left and not keys.right and abs(self.g) < 0x100
            x, y = self.vx, self.vy
        return x, y

    def start_spindash(self):
        self.spin, self.crouch = 0, False
        self.g = self.vx = self.vy = 0

    def spindash(self, keys, pressed):
        if not keys.down:
            speed = (0xB00 if self.super else 0x800) + (self.spin // 256) * 0x80
            self.g = -speed if self.left_facing else speed
            self.roll, self.spin = True, SPIN_NONE
            return
        if self.spin:
            self.spin -= self.spin // 32
        if pressed:
            self.spin = min(self.spin + 0x200, 0x800)

    def jump(self):
        power = 0x380 if self.water else 0x800 if self.super else 0x680
        self.vx += (self.cos(self.angle - 64) * power) >> 8
        self.vy += (self.sin(self.angle - 64) * power) >> 8
        self.air = self.jumping = True
        self.crouch = self.look_up = False
        self.roll_jump = self.roll
        self.roll = True

    def too_steep(self):
        return 0x60 <= self.angle < 0xA0

    def slope_resist(self):
        if self.too_steep():
            return
        f = (self.sin(self.angle) * 0x20) >> 8
        if self.g != 0 or abs(f) >= 13:
            self.g += f

    def roll_repel(self):
        if self.too_steep():
            return
        f = (self.sin(self.angle) * 0x50) >> 8
        with_him = f < 0 if self.g < 0 else f >= 0
        self.g += f if with_him else f >> 2

    def move(self, keys):
        g, top, acc, dec = self.g, self.top, self.acc, self.dec
        if self.lock == 0:
            if keys.left:
                if g > 0:
                    g -= dec
                    if g < 0:
                        g = -0x80
                else:
                    self.left_facing = True
                    faster = g - acc
                    g = faster if faster > -top else min(g, -top)
            if keys.right:
                if g < 0:
                    g += dec
                    if g >= 0:
                        g = 0x80
                else:
                    self.left_facing = False
                    faster = g + acc
                    g = faster if faster < top else max(g, top)
        if not (keys.left or keys.right):
            slow = 0xC if self.super else acc
            g = max(g - slow, 0) if g > 0 else min(g + slow, 0)
        self.g = g
        self.vx = (self.cos(self.angle) * g) >> 8
        self.vy = (self.sin(self.angle) * g) >> 8

    def roll_speed(self, keys):
        g = self.g
        if self.lock == 0:
            if keys.left and g > 0:
                g -= 0x20
                if g < 0:
                    g = -0x80
            if keys.right and g < 0:
                g += 0x20
                if g >= 0:
                    g = 0x80
        slow = 6 if self.super else self.acc >> 1
        g = max(g - slow, 0) if g > 0 else min(g + slow, 0)
        if abs(g) < 0x80:
            self.roll = False
        self.g = g
        self.vx = max(-0x1000, min(0x1000, (self.cos(self.angle) * g) >> 8))
        self.vy = (self.sin(self.angle) * g) >> 8

    def jump_height(self, keys):
        if self.jumping:
            cap = -0x200 if self.water else -0x400
            if self.vy < cap and not keys.held:
                self.vy = cap
        elif self.vy < -0xFC0:
            self.vy = -0xFC0

    def change_direction(self, keys):
        x, top, acc = self.vx, self.top, 2 * self.acc
        if not self.roll_jump:
            if keys.left:
                faster = x - acc
                x = faster if faster > -top else min(x, -top)
            if keys.right:
                faster = x + acc
                x = faster if faster < top else max(x, top)
        if -0x400 <= self.vy < 0:
            x -= x >> 5
        self.vx = x

    def heading(self):
        x, y = self.vx, self.vy
        if not x and not y:
            return 0x40
        ax, ay = abs(x), abs(y)
        a = ARCTAN[ay * 256 // ax] if ay < ax else 0x40 - ARCTAN[ax * 256 // ay]
        if x < 0:
            a = 0x80 - a
        if y < 0:
            a = 0x100 - a
        return a & 255

    def end(self, contact):
        if self.air:
            self.level_collision(contact)
            return
        if self.spin != SPIN_NONE:
            if not contact.ground:
                self.air = True
                self.spin = SPIN_NONE
            self.angle = contact.angle
            return
        if contact.wall:
            self.g = self.vx = self.vy = 0
        self.angle = contact.angle
        self.air = not contact.ground
        self.slope_repel()
        if self.air:
            self.roll_jump = self.jumping = False

    def level_collision(self, contact):
        down = (self.heading() - 0x20) & 0xC0 == 0
        if contact.wall:
            self.vx = 0
        if not contact.ground:
            if contact.ceiling:
                self.vy = 0
            return
        a = self.angle = contact.angle
        if not down or (a + 0x20) & 0x40 == 0 and (a + 0x10) & 0x20 == 0:
            self.vy = 0
            self.g = self.vx
        else:
            if (a + 0x20) & 0x40:
                self.vx = 0
                self.vy = min(self.vy, 0xFC0)
            else:
                self.vy >>= 1
            self.g = self.vy if signed8(a) >= 0 else -self.vy
        self.air = self.roll = self.roll_jump = self.jumping = False

    def slope_repel(self):
        if self.lock:
            self.lock -= 1
            return
        a = self.angle
        if (a + 0x18) & 255 < 0x30 or abs(self.g) >= 0x280:
            return
        self.lock = 30
        turned = (a + 0x30) & 255
        if turned >= 0x60:
            self.air = True
        elif turned < 0x30:
            self.g -= 0x80
        else:
            self.g += 0x80

    def surface(self, entering):
        if entering:
            self.vx >>= 1
            self.vy >>= 2
        else:
            if self.vy >= -0x400:
                self.vy *= 2
            self.vy = max(self.vy, -0x1000)


FLOOR, LEFT_WALL, ROOF, RIGHT_WALL = range(4)


class Mania(Sim):
    unit = 1 / 16
    ROWS = [(0x60000, 0xC00, 0x1800, 0x8000, 0x600, 0x68000, -0x40000), (0x30000, 0x600, 0xC00, 0x4000, 0x300, 0x38000, -0x20000),
            (0xA0000, 0x3000, 0x6000, 0x10000, 0x600, 0x80000, -0x40000), (0x50000, 0x1800, 0x3000, 0x8000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0x8000, 0x600, 0x68000, -0x40000), (0x60000, 0xC00, 0x1800, 0x4000, 0x300, 0x38000, -0x20000),
            (0xC0000, 0x1800, 0x3000, 0x8000, 0x600, 0x80000, -0x40000), (0x60000, 0xC00, 0x1800, 0x4000, 0x300, 0x38000, -0x20000)]

    def __init__(self, *a):
        self.side = FLOOR
        self.first_air = False      # the step after rolling off an edge
        super().__init__(*a)

    def configure(self, super_, water, shoes):
        super().configure(super_, water, shoes)
        row = (1 if water else 0) + (2 if super_ else 0) + (4 if shoes else 0)
        self.top, self.acc, self.air_acc, self.skid, self.roll_fric, self.power, self.cap = self.ROWS[row]
        self.slow = self.acc >> (1 if shoes else 2 if super_ else 0)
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
            self.ground_movement(keys)
            if self.crouch:
                if pressed and keys.down:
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
        speed = ((self.spin >> 1) & 0x7FFF8000) + (0xB0000 if self.super else 0x80000)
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
        self.jumping = False

    def ground_movement(self, keys):
        a, slope = self.angle, self.sin(self.angle) * 32
        if self.lock > 0:
            self.lock -= 1
            self.g += slope
        else:
            if keys.left:
                if self.g > -self.top:
                    if self.g <= 0:
                        self.g -= self.acc
                    else:
                        self.g = -self.skid if self.g < self.skid else self.g - self.skid
                if self.g <= 0:
                    self.left_facing = True
            if keys.right:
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
            self.g += 0x2000
        if keys.left and self.g > 0:
            self.g -= 0x2000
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
        if -0x40000 < self.vy < 0:
            self.vx -= self.vx >> 5
        if keys.left and self.vx > -self.top:
            self.vx -= self.air_acc
        if keys.right and self.vx < self.top:
            self.vx += self.air_acc

    def air_movement(self, keys):
        self.vy += self.gravity
        if self.vy < self.cap and self.jumping and not keys.held:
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


PROFILES = {1: MegaDrive, 2: Mania}
