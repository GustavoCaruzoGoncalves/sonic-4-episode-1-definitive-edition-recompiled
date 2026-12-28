"""Shared by switch_profile.py and switch_order.py: names for addresses, and whether a profile
belongs to a program at all. One from another build gives plausible nonsense."""
import bisect, struct, subprocess, sys

def symbols(nm, elf, plain=False):
    """address (hex text) -> function name"""
    table = []
    for line in subprocess.run([nm, "-n" if plain else "-nC", elf], capture_output=True, text=True).stdout.split("\n"):
        p = line.split(None, 2)
        if len(p) == 3 and p[1] in "tTwW" and not p[2].startswith("$"): table.append((int(p[0], 16), p[2] if plain else p[2].split("(")[0][-60:]))
    starts = [a for a, _ in table]
    def name(a):
        i = bisect.bisect_right(starts, int(a, 16)) - 1
        return table[i][1] if i >= 0 else "??"
    return name

def check(elf, returns):
    """Every return address must follow a call."""
    if not returns: sys.exit("No samples between these frames.")
    data = open(elf, "rb").read()
    at, count = struct.unpack_from("<Q", data, 32)[0], struct.unpack_from("<H", data, 56)[0]
    va, off, size = next((h[3], h[2], h[5]) for h in (struct.unpack_from("<IIQQQQQQ", data, at + 56 * i) for i in range(count)) if h[0] == 1 and h[1] & 1)
    good = 0
    for r in returns:
        a = int(r, 16) - 4 - va
        w = struct.unpack_from("<I", data, off + a)[0] if 0 <= a < size - 3 else 0
        good += w >> 26 == 0x25 or w & 0xFFFFFC1F == 0xD63F0000
    if good < 0.9 * len(returns): sys.exit(f"Only {100 * good / len(returns):.0f}% of the return addresses fit {elf}: the profile is from another build.")
