#!/usr/bin/env python3
"""Virtual controllers with the ids of real ones, to test identification on Linux (needs write
access to /dev/uinput). They prove what the game does with a vendor and product id and with the
buttons that follow, not that a physical controller works.

    virtual_pads.py FIFO        then write to FIFO, one per line:
      add NAME | del NAME | tap NAME BUTTON [ms] | hold NAME BUTTON | free NAME BUTTON
      stick NAME X Y | sleep SECONDS | quit
"""
import fcntl
import os
import struct
import sys
import time

U = ord("U") << 8
SET_EV, SET_KEY, SET_ABS = (1 << 30 | 4 << 16 | U | n for n in (100, 101, 103))
CREATE, DESTROY = U | 1, U | 2
MODELS = {      # vendor, product, version, name
    "xbox360": (0x045E, 0x028E, 0x114, "Microsoft X-Box 360 pad"),
    "xboxone": (0x045E, 0x02EA, 0x301, "Microsoft X-Box One S pad"),
    "xboxseries": (0x045E, 0x0B12, 0x511, "Microsoft Xbox Series S|X Controller"),
    "ps3": (0x054C, 0x0268, 0x8111, "Sony PLAYSTATION(R)3 Controller"),
    "ps4": (0x054C, 0x09CC, 0x8111, "Sony Interactive Entertainment Wireless Controller"),
    "ps5": (0x054C, 0x0CE6, 0x8111, "Sony Interactive Entertainment DualSense Wireless Controller"),
    "pro": (0x057E, 0x2009, 0x8111, "Nintendo Switch Pro Controller"),
    "generic": (0x1234, 0x5678, 0x110, "USB Gamepad"),
    "newxbox": (0x045E, 0xFFF1, 0x100, "Unknown thing"),
}
BUTTONS = dict(a=0x130, b=0x131, x=0x133, y=0x134, lb=0x136, rb=0x137, select=0x13A, start=0x13B, mode=0x13C, l3=0x13D, r3=0x13E)
AXES = dict(up=(17, -1), down=(17, 1), left=(16, -1), right=(16, 1), lt=(2, 255), rt=(5, 255))
RANGES = {0: (-32768, 32767), 1: (-32768, 32767), 2: (0, 255), 3: (-32768, 32767), 4: (-32768, 32767), 5: (0, 255), 16: (-1, 1), 17: (-1, 1)}


# The same buttons as the kernel driver of each controller has them, since SDL goes by their order.
def layout(model):
    buttons, axes, ranges = dict(BUTTONS), dict(AXES), dict(RANGES)
    if model in ("ps3", "ps4", "ps5", "pro"):
        buttons.update(x=0x134, y=0x133, l2=0x138, r2=0x139)
    if model == "pro":
        buttons.update(capture=0x135, lt=0x138, rt=0x139)
        del axes["lt"], axes["rt"], ranges[2], ranges[5], buttons["l2"], buttons["r2"]
    if model == "ps3":
        buttons.update(up=0x220, down=0x221, left=0x222, right=0x223)
        for name in ("up", "down", "left", "right"):
            del axes[name]
        del ranges[16], ranges[17]
    return buttons, axes, ranges


class Pad:
    def __init__(self, model):
        self.buttons, self.axes, ranges = layout(model)
        vendor, product, version, name = MODELS[model]
        self.f = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        for kind in (1, 3):
            fcntl.ioctl(self.f, SET_EV, kind)
        for code in self.buttons.values():
            fcntl.ioctl(self.f, SET_KEY, code)
        low, high = [0] * 64, [0] * 64
        for axis, (a, b) in ranges.items():
            fcntl.ioctl(self.f, SET_ABS, axis)
            low[axis], high[axis] = a, b
        os.write(self.f, struct.pack("80s4HI", name.encode(), 3, vendor, product, version, 0)
                 + struct.pack("64i", *high) + struct.pack("64i", *low) + bytes(512))
        fcntl.ioctl(self.f, CREATE)

    def event(self, kind, code, value):
        os.write(self.f, struct.pack("qqHHi", 0, 0, kind, code, value) + struct.pack("qqHHi", 0, 0, 0, 0, 0))

    def press(self, button, on):
        if button in self.buttons:
            self.event(1, self.buttons[button], on)
        else:
            axis, value = self.axes[button]
            self.event(3, axis, value if on else 0)

    def close(self):
        fcntl.ioctl(self.f, DESTROY)
        os.close(self.f)


def run(pads, w):
    if w[0] == "quit":
        sys.exit()
    elif w[0] == "sleep":
        time.sleep(float(w[1]))
    elif w[0] == "add":
        pads[w[1]] = Pad(w[1])
    elif w[0] == "del":
        pads.pop(w[1]).close()
    elif w[0] == "tap":
        pads[w[1]].press(w[2], 1)
        time.sleep(int(w[3]) / 1000 if len(w) > 3 else 0.12)
        pads[w[1]].press(w[2], 0)
        time.sleep(0.05)
    elif w[0] in ("hold", "free"):
        pads[w[1]].press(w[2], w[0] == "hold")
    elif w[0] == "stick":
        pads[w[1]].event(3, 0, int(w[2]))
        pads[w[1]].event(3, 1, int(w[3]))


def main():
    pads = {}
    if not os.path.exists(sys.argv[1]):
        os.mkfifo(sys.argv[1])
    while True:
        with open(sys.argv[1]) as commands:
            for line in commands:
                try:
                    if line.strip():
                        run(pads, line.split())
                except (KeyError, IndexError, OSError) as e:
                    print(line.strip(), repr(e), flush=True)


if __name__ == "__main__":
    main()
