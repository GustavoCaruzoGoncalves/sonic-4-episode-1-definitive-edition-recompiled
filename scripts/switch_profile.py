#!/usr/bin/env python3
"""Where the processor time goes: switch_profile.py PROFILE ELF ADDR2LINE [FIRST_FRAME LAST_FRAME]

A thread that computed and then went to sleep is found asleep, so samples inside a waiting
system call say nothing about what it computed. They are left out, each remaining sample
counts once, and the thread's processor time (measured by the kernel) is shared among them.
"asleep" is how many samples that left out; a thread that wakes too often has to be counted
where it waits, not here."""
import collections, sys
from switch_elf import check, symbols
prof, elf, tool = sys.argv[1:4]
lo, hi = (int(sys.argv[4]), int(sys.argv[5])) if len(sys.argv) > 5 else (0, 1 << 30)
names, rows = {}, []
for line in open(prof):
    p = line.split()
    if p[0] == "T": names[int(p[1])] = " ".join(p[2:])
    elif lo <= int(p[0]) <= hi: rows.append((int(p[1]), int(p[2]), p[3], p[4]))
check(elf, [r[3] for r in rows])
# The symbol table, not the line table: libnx's system calls have no lines, and addr2line
# then answers with a neighbour's name.
name = symbols(tool.replace("addr2line", "nm"), elf)
where = {a: name(a) for a in {r[2] for r in rows} | {r[3] for r in rows}}
total = sum(r[1] for r in rows)
WAITS = ("svcWait", "svcSleepThread", "svcArbitrateLock", "svcSendSyncRequest", "svcReplyAndReceive")
spent, asleep = collections.Counter(), collections.Counter()
by = collections.defaultdict(collections.Counter)
callers = collections.defaultdict(collections.Counter)
for t, us, pc, lr in rows:
    spent[t] += us
    if where[pc].startswith(WAITS): asleep[t] += 1; continue
    by[t][where[pc]] += 1
    callers[(t, where[pc])][where[lr]] += 1
print(f"{len(rows)} samples, {total / 1e6:.1f} s of processor time")
for t in sorted(by, key=lambda t: -spent[t]):
    mine = sum(by[t].values())
    if spent[t] < total * 0.02: continue
    print(f"\n{names.get(t, t)}: {100 * spent[t] / total:.1f}% of all, {mine} samples, {asleep[t]} asleep")
    for fn, us in by[t].most_common(14):
        if us < mine * 0.015: break
        print(f"  {100 * us / mine:5.1f}%  {fn:<60} <- {callers[(t, fn)].most_common(1)[0][0]}")
