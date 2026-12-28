#!/usr/bin/env python3
"""Replay a recorded input file on Android devices and report frame statistics.

Needs a debuggable APK (run-as, and src/debug/AndroidManifest.xml to start the
game). Saves and trophies go to files/bench_gamedata, emptied for each run: the
player's files/gamedata is not used.

  android_bench.py --rec splash.rec --stop 3600 --out DIR --label base \
      --serial A --serial B --env RSX_VK_OFFSCREEN_RES=1080 --shot 2400
"""
import argparse, re, subprocess, sys, threading, time
from pathlib import Path

PKG = "com.sonic4recomp"
EXT = f"/storage/emulated/0/Android/data/{PKG}/files"
FILES = f"/data/user/0/{PKG}/files"


def adb(serial, *args, timeout=30, binary=False):
    r = subprocess.run(["adb", "-s", serial, *args], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
    return r.stdout if binary else r.stdout.decode(errors="replace").strip()


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))] if v else 0.0


def parse(text, lo, hi):
    """Per-frame intervals from PS3_FRAMELOG cannot be tied to flips; the
    per-second lines carry the flip number, so windows are chosen by it."""
    rows, cur = [], {}
    for line in text.splitlines():
        if line.startswith("[gpu-time]"):
            m = re.search(r"draw_ms=([\d.]+) present_ms=([\d.]+)", line)
            cur["gdraw"], cur["gpres"] = float(m[1]), float(m[2])
        elif line.startswith("[frame-dist]"):
            m = re.search(r"p95_ms=([\d.]+) p99_ms=([\d.]+) max_ms=([\d.]+)", line)
            cur["p95"], cur["p99"], cur["max"] = map(float, m.groups())
        elif line.startswith("[vk-sync]"):
            m = re.search(r"flip=(\d+).*submit_ms=([\d.]+) fence_wait_ms=([\d.]+) draws=(\d+) indexed=(\d+) rps=(\d+)", line)
            if m:
                cur.update(submit=float(m[2]), fence=float(m[3]), draws=int(m[4]) + int(m[5]), rps=int(m[6]))
        elif line.startswith("[frame-cost]"):
            m = re.search(r"present_ms=([\d.]+) drain_ms=([\d.]+)", line)
            cur["present"], cur["drain"] = float(m[1]), float(m[2])
        elif line.startswith("[RSX FPS]"):
            m = re.search(r"flip=(\d+) display=([\d.]+)", line)
            cur["flip"], cur["fps"] = int(m[1]), float(m[2])
            rows.append(cur)
            cur = {}
    return [r for r in rows if lo <= r["flip"] <= hi]


def summary(rows):
    if not rows:
        return "no samples"
    frames = sum(r["fps"] for r in rows)
    def per(k):
        return sum(r.get(k, 0) for r in rows) / frames
    def avg(k):
        v = [r[k] for r in rows if k in r]
        return sum(v) / len(v) if v else 0.0
    f = [r["fps"] for r in rows]
    return (f"s={len(rows)} fps avg={sum(f)/len(f):.1f} min={min(f):.1f} p5={pct(f, .05):.1f} | "
            f"p95={avg('p95'):.1f} p99={avg('p99'):.1f} max={max(r.get('max', 0) for r in rows):.0f} ms | "
            f"gpu draw={avg('gdraw'):.2f} present={avg('gpres'):.2f} | cpu drain={avg('drain'):.2f} "
            f"present={avg('present'):.2f} fence={per('fence'):.2f} submit={per('submit'):.2f} ms/f | "
            f"draws={per('draws'):.0f} rps={per('rps'):.1f}")


def run(serial, a, results):
    out = Path(a.out) / f"{a.label}_{serial[-4:]}"
    game = f"{PKG}:game"
    try:
        if adb(serial, "shell", "pidof", game):
            results[serial] = "a game session is already running on the device; not touched"
            return
        rec = Path(a.rec).read_text().splitlines()
        cut = [l for l in rec if l.startswith("#") or int(l.split()[0]) < a.stop] + [f"{a.stop} 0x0000 128 128 128 128"]
        tmp = out.with_suffix(".rec"); tmp.write_text("\n".join(cut) + "\n")
        env = {"PS3_GAMEDATA_ROOT": f"{FILES}/bench_gamedata", "PAD_REPLAY": f"{EXT}/bench.rec",
               "PS3RECOMP_VK_FPS": "1", "PS3RECOMP_VK_GPU_TIMER": "1", "SONIC4_TROPHY_NOTIFY": "0"}
        env.update(e.split("=", 1) for e in a.env)
        envf = out.with_suffix(".env"); envf.write_text("".join(f"{k}={v}\n" for k, v in env.items()))
        adb(serial, "shell", f"mkdir -p {EXT}; run-as {PKG} sh -c 'rm -rf files/bench_gamedata; mkdir files/bench_gamedata'; input keyevent KEYCODE_WAKEUP")
        adb(serial, "push", str(tmp), f"{EXT}/bench.rec"); adb(serial, "push", str(envf), f"{EXT}/bench.env")
        therm = "dumpsys battery | grep -E 'temperature|level'; dumpsys thermalservice | grep -m1 'Thermal Status'"
        before = adb(serial, "shell", therm)
        # A run that never starts must not be reported with the log of the one before.
        adb(serial, "shell", f"run-as {PKG} rm -f files/sonic4.log")
        if adb(serial, "shell", f"run-as {PKG} ls files/sonic4.log 2>/dev/null"):
            results[serial] = "could not remove the previous log; not run"; return
        start = adb(serial, "shell", "am", "start", "-n", f"{PKG}/.Sonic4Activity")
        if "Error" in start or "Exception" in start:
            results[serial] = start; return
        t0, shots, gone, mem = time.time(), list(a.shot), 0, ""
        while time.time() - t0 < a.limit:
            time.sleep(2)
            gone = gone + 1 if not adb(serial, "shell", "pidof", game) else 0
            if gone >= 2:
                break
            if shots or not mem:
                m = re.findall(r"\[RSX FPS\] flip=(\d+)", adb(serial, "shell", f"run-as {PKG} tail -c 4000 files/sonic4.log"))
                if m and shots and int(m[-1]) >= shots[0]:
                    s = shots.pop(0)
                    out.with_name(out.name + f"_{s}.png").write_bytes(adb(serial, "exec-out", "screencap", "-p", binary=True))
                if m and not mem and int(m[-1]) >= a.lo:
                    mem = " ".join(re.findall(r"TOTAL PSS:\s+\d+", adb(serial, "shell", "dumpsys", "meminfo", game)))
        else:
            adb(serial, "shell", f"run-as {PKG} kill $(pidof {game})")
        log = adb(serial, "exec-out", "run-as", PKG, "cat", "files/sonic4.log", timeout=60)
        out.with_suffix(".log").write_text(log)
        rows = parse(log, a.lo, a.stop)
        if "PAD_REPLAY complete" not in log:
            results[serial] = f"INVALID: the replay did not finish ({len(rows)} samples)"; return
        results[serial] = (summary(rows) + f"\n    {mem} | {time.time()-t0:.0f}s | before: {before.split()} after: "
                           f"{adb(serial, 'shell', therm).split()}")
    except subprocess.TimeoutExpired as e:
        results[serial] = f"adb timed out: {e.cmd[3:6]}"
    finally:
        try:
            adb(serial, "shell", f"rm -f {EXT}/bench.env {EXT}/bench.rec", timeout=10)
        except subprocess.TimeoutExpired:
            pass


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--serial", action="append", required=True)
    p.add_argument("--rec", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--label", required=True)
    p.add_argument("--env", action="append", default=[])
    p.add_argument("--lo", type=int, default=1300, help="first flip measured")
    p.add_argument("--stop", type=int, default=3600, help="flip the replay ends at")
    p.add_argument("--shot", type=int, action="append", default=[], help="screenshot at this flip")
    p.add_argument("--limit", type=int, default=150, help="seconds before the run is stopped")
    a = p.parse_args()
    Path(a.out).mkdir(parents=True, exist_ok=True)
    results = {}
    ts = [threading.Thread(target=run, args=(s, a, results)) for s in a.serial]
    [t.start() for t in ts]; [t.join() for t in ts]
    for s in a.serial:
        print(f"{a.label} {s}: {results.get(s)}")
