#!/usr/bin/env python3
"""Join sampler output with the linker map: sample_report.py samples.txt runtime.map [top]"""
import bisect, re, sys
S, M = sys.argv[1:3]; top = int(sys.argv[3]) if len(sys.argv) > 3 else 12
syms = []
for l in open(M, errors="replace"):
    m = re.match(r"\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s+(.*)", l)
    if m: syms.append((int(m[2], 16), m[1], m[3].split()[-1]))
syms.sort(); addr = [s[0] for s in syms]
base = 0x140000000
T, mods, per = {}, [], {}
for l in open(S, errors="replace"):
    p = l.split()
    if p[0] == "E": print("seconds", p[1], "rounds", p[2])
    elif p[0] == "T": T[p[1]] = (float(p[2]), int(p[3]), " ".join(p[4:]))
    elif p[0] == "M": mods.append((int(p[1], 16), int(p[2], 16), p[3]))
    elif p[0] == "S": per.setdefault(p[1], []).append((int(p[2], 16), int(p[3]), int(p[4], 16)))
def name(ip):
    for b, n, m in mods:
        if b <= ip < b + n:
            if m.lower().startswith("ps3-native"):
                i = bisect.bisect_right(addr, ip - b + base) - 1
                return f"{syms[i][1][:70]} [{syms[i][2]}]"
            return m
    return "?"
print(f"total cores {sum(t[0] for t in T.values()):.2f}")
for tid, (cpu, n, nm) in sorted(T.items(), key=lambda x: -x[1][0]):
    if cpu < .01: continue
    h = {}
    for ip, k, ca in per.get(tid, []):
        key = name(ip) + (" <- " + name(ca) if ca else "")   # first return address into the game
        h[key] = h.get(key, 0) + k
    tot = sum(h.values()) or 1
    print(f"\n== {nm} tid={tid} cores={cpu:.2f} samples={n}")
    for k, v in sorted(h.items(), key=lambda x: -x[1])[:top]: print(f"  {100*v/tot:5.1f}%  {k}")
