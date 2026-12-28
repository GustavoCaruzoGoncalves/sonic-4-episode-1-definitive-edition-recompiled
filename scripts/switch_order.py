#!/usr/bin/env python3
"""Order of the hot functions in the Switch program, from sampling profiles:
  switch_order.py NM OUT PROFILE ELF [PROFILE ELF ...]
The processor's instruction cache and address cache are small for this program: functions of
one thread that run in the same frame are put side by side. GNU ld reads the result with
--section-ordering-file; a function that no longer exists is simply not found."""
import collections, sys
from switch_elf import check, symbols
nm, out, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
threads = collections.defaultdict(collections.Counter)
for prof, elf in zip(rest[::2], rest[1::2]):
    names, rows = {}, []
    for line in open(prof):
        p = line.split()
        if p[0] == "T": names[p[1]] = " ".join(p[2:])
        else: rows.append(p)
    check(elf, [p[4] for p in rows])
    name = symbols(nm, elf, plain=True)
    for p in rows:
        f = name(p[3])
        if not f.startswith("svc"): threads[names.get(p[1], "?")][f] += 1
total = {f: sum(t[f] for t in threads.values()) for t in threads.values() for f in t}
groups = collections.defaultdict(list)
for f, n in total.items():
    if n > 1: groups[max(threads, key=lambda t: threads[t][f])].append((-n, f))
order = [f for t in sorted(groups, key=lambda t: sum(n for n, _ in groups[t])) for _, f in sorted(groups[t])]
with open(out, "w") as o:
    o.write(".text : {\n  *(.crt0)\n" +            # the program has to begin with its start code
            "".join(f"  *(.text.{f} .text.hot.{f} .text.unlikely.{f})\n" for f in order) + "}\n")
print(len(order), "functions ->", out)
