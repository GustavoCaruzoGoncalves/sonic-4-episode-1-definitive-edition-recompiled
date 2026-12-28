#!/usr/bin/env python3
"""Drives the running game with virtual controllers (dev/nx_virtual_pads.c): switch_pads_test.py STEP...
  add:left  tap:0:A  hold:0:SL+SR:800  stick:0:0:32767:300  shot:FILE  wait:500  remove:0   each prints the new lines of the log"""
import importlib.util, sys, time
from pathlib import Path
s = importlib.util.spec_from_file_location("sd", Path(__file__).with_name("switch_dev.py")); m = importlib.util.module_from_spec(s); s.loader.exec_module(m)
BIT = {n: b for b, n in enumerate("A B X Y L3 R3 L R ZL ZR PLUS MINUS LEFT UP RIGHT DOWN".split())} | {"LSL": 24, "LSR": 25, "RSL": 26, "RSR": 27}
kind = {}
def bits(names, n):
    v = 0
    for k in filter(None, names.split("+")): v |= 1 << BIT[("L" if kind.get(n, "left") == "left" else "R") + k if k in ("SL", "SR") else k]
    return v
def main():
    hit = m.find()
    if not hit or hit[1] != "game": sys.exit("the game is not running")
    ip = hit[0]; cursor = 0
    def news():
        nonlocal cursor
        note, data = m.call(ip, f"log {cursor}")
        cursor = int(note)
        return [l for l in data.decode(errors="replace").splitlines() if "[switch-pads" in l or "[switch-input" in l or "[switch-touch" in l or "stage begins" in l]
    news()
    pad = lambda w: m.call(ip, "pad " + w)[0]
    for step in sys.argv[1:]:
        c, *r = step.split(":")
        try:
            if c == "add": n = pad("add " + r[0]); kind[n] = r[0]; print("  ->", n); time.sleep(1.2)
            elif c == "kind": kind[r[0]] = r[1]
            elif c == "remove": print("  ->", pad("remove " + r[0])); time.sleep(1.2)
            elif c in ("tap", "hold"):
                pad(f"set {r[0]} {bits(r[1], r[0]):x} 0 0 0 0"); time.sleep(int(r[2]) / 1000 if len(r) > 2 else .08); pad(f"set {r[0]} 0 0 0 0 0"); time.sleep(.15)
            elif c == "press": pad(f"set {r[0]} {bits(r[1], r[0]):x} 0 0 0 0"); time.sleep(.15)
            elif c == "stick":
                xy = f"{r[1]} {r[2]}"; pad(f"set {r[0]} 0 " + (f"0 0 {xy}" if kind.get(r[0]) == "right" else f"{xy} 0 0")); time.sleep(int(r[3]) / 1000 if len(r) > 3 else .08); pad(f"set {r[0]} 0 0 0 0 0"); time.sleep(.15)
            elif c == "rstick": pad(f"set {r[0]} 0 0 0 {r[1]} {r[2]}"); time.sleep(.1); pad(f"set {r[0]} 0 0 0 0 0"); time.sleep(.15)
            elif c == "touch": m.call(ip, f"touch 80 {r[0]}:{r[1]}:{r[0]}:{r[1]}"); time.sleep(.3)
            elif c == "shot": Path(r[0]).write_bytes(m.call(ip, "shot")[1])
            elif c == "wait": time.sleep(int(r[0]) / 1000)
            else: sys.exit("unknown step " + step)
        except m.Refused as e: print("  refused:", e)
        print(step); [print("     ", l) for l in news()]
main()
