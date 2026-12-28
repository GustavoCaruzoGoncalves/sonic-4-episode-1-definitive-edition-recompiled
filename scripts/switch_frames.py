#!/usr/bin/env python3
"""Frame times of recorded runs, whole and by section: switch_frames.py [-s NAME:FIRST:LAST ...] RUN_DIR ...
Reads frames.csv (NX_FRAMES). 1% low: the mean rate of the slowest hundredth of the frames.
A frame counts as late when it stayed for more than one 60 Hz period, with 2 ms to spare."""
import csv, sys
args, sections = sys.argv[1:], []
while args and args[0] == "-s": sections.append(args[1].split(":")); args = args[2:]
sections = sections or [("act", 3330, 7110)]
def low(ms, part): k = max(1, int(len(ms) * part)); w = sorted(ms)[-k:]; return 1000 * k / sum(w)
print(f"{'':26}  fps   1%low 0.1%low  mean   p95    p99   p99.9   max   late  draws | main  draw  video sound mixer  (ms)")
for run in args:
    rows = [{k: float(v) for k, v in r.items()} for r in csv.DictReader(open(run + "/frames.csv"))]
    for name, a, b in sections:
        q = [r for r in rows if int(a) <= r["step"] < int(b)]
        if len(q) < 5: continue
        ms = [r["ms"] for r in q]; s = sorted(ms); p = lambda x: s[min(len(s) - 1, int(len(s) * x))]; av = lambda k: sum(r[k] for r in q) / len(q)
        print(f"{run.rstrip('/').split('-')[-1][:10]:10} {name[:15]:15}{1000 * len(ms) / sum(ms):6.1f}{low(ms, .01):7.1f}{low(ms, .001):7.1f}{av('ms'):7.2f}{p(.95):7.2f}{p(.99):7.2f}{p(.999):7.2f}{s[-1]:7.1f}"
              f"{sum(m > 18.67 for m in ms):6d}{av('draws'):7.0f} |{av('main'):5.1f}{av('draw'):6.1f}{av('video'):6.1f}{av('spu'):6.1f}{av('mixer'):6.1f}")
