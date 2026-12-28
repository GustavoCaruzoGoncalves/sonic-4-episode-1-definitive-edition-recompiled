#!/usr/bin/env python3
"""Summary of a switch_dev.py run: frame times by section, and processor time by thread.
  switch_bench_report.py RUN_DIR [NAME:FIRST_FLIP:LAST_FLIP ...]"""
import collections, csv, re, sys
run = sys.argv[1]
parts = [(n, int(a), int(b)) for n, a, b in (x.split(":") for x in sys.argv[2:])] or [("menus", 300, 1880), ("level", 1900, 2746)]
rows = [{k: float(v) for k, v in r.items()} for r in csv.DictReader(open(run + "/bench.csv"))]
flip, seconds, use = 0, collections.Counter(), collections.defaultdict(collections.Counter)
where = lambda f: next((n for n, a, b in parts if a <= f < b), None)
for line in open(run + "/sonic4.log", errors="replace"):
    if m := re.match(r"\[bench\] flip=(\d+)", line): flip = int(m[1]); seconds[where(flip)] += 1
    elif m := re.match(r"\[switch-cpu\] (.*?) +core%= *([\d.]+)", line): use[where(flip)][m[1]] += float(m[2])
for name, a, b in parts:
    q = [r for r in rows if a <= r["flip"] < b]
    if not q: continue
    frames, wall = sum(r["frames"] for r in q), sum(r["wall_ms"] for r in q)
    cpu = sum(r["cpu_ms"] for r in q)
    print(f"{name}: {len(q)} s, {frames / wall * 1000:.1f} fps (worst second {min(r['frames'] / r['wall_ms'] * 1000 for r in q):.1f}), "
          f"cores busy {cpu / wall:.2f} (peak {max(r['cpu_ms'] / r['wall_ms'] for r in q):.2f}), "
          f"median of p95 {sorted(r['p95_ms'] for r in q)[len(q) // 2]:.1f} ms, longest frame {max(r['max_ms'] for r in q):.1f} ms, draws/frame {sum(r['draws'] for r in q) / frames:.0f}")
    for t, v in use[name].most_common(9): print(f"   {t:24s}{v / seconds[name]:6.1f}% of a core")
