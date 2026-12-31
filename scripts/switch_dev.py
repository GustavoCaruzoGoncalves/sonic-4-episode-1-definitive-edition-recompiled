#!/usr/bin/env python3
"""Drive the Switch from the PC while sonic4-dev.nro (or a game it started) is open.

  switch_dev.py find | info | ls [DIR] | get PATH [FILE] | put FILE [PATH]
  switch_dev.py run NRO [ARGS] | stop | log [-f] | shot [FILE] | video SECONDS [FILE]
  switch_dev.py key BUTTONS_HEX [MS] [LX LY]
  switch_dev.py touch MS X:Y[:X2:Y2] ...      one path for each finger, in 1280x720
  switch_dev.py test NRO [--seconds N] [--shots N] [--get PATH ...]
      send, start, follow the log, wait for the end, collect everything in
      build/switch/runs/<time>/
Paths are below switch/sonic4-probe on the SD card. The token is build/switch/dev.token
and the same file has to be on the card. SWITCH_IP skips the search.
"""
import argparse, os, socket, subprocess, sys, time, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "build/switch"
PORT = int(os.environ.get("SWITCH_PORT", 28290))
CACHE = ROOT / "dev.address"

class Refused(Exception): pass

def neighbours():
    """The other addresses of this /24. Not a broadcast: a firewall such as ufw drops the
    answer to one, because it comes from an address nothing was sent to."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try: s.connect(("192.0.2.1", 9)); own = s.getsockname()[0]     # sends nothing
    except OSError: return []
    finally: s.close()
    base = own.rsplit(".", 1)[0]
    return [f"{base}.{n}" for n in range(1, 255) if f"{base}.{n}" != own]

def ask(*ips, wait=0.4):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(wait)
    try:
        for ip in ips:
            try: s.sendto(b"sonic4-dev?", (ip, PORT))
            except OSError: pass
        while True:
            data, who = s.recvfrom(64)
            if data.startswith(b"sonic4-dev "): return who[0], data[11:].decode()
    except OSError: return None
    finally: s.close()

def find(seconds=3):
    end = time.monotonic() + seconds
    known = os.environ.get("SWITCH_IP") or (CACHE.read_text().strip() if CACHE.exists() else None)
    while True:
        hit = (known and ask(known)) or (None if os.environ.get("SWITCH_IP") else ask(*neighbours(), wait=1.0))
        if hit:
            if hit[0] != known: CACHE.write_text(hit[0])
            return hit
        if time.monotonic() > end: return None

def call(ip, command, body=None, timeout=12):
    with socket.create_connection((ip, PORT), timeout=timeout) as s:
        token = (ROOT / "dev.token").read_text().strip()
        s.sendall(f"{token} {command}\n".encode())
        if body is not None:
            try: s.sendall(body)
            except (BrokenPipeError, ConnectionResetError): pass     # the answer says why
        f = s.makefile("rb")
        head = f.readline().decode().rstrip("\n")
        if not head.startswith("OK "): raise Refused(head or "connection closed")
        _, size, note = head.split(" ", 2)
        data = f.read(int(size))
        if len(data) != int(size): raise Refused(f"short answer: {len(data)} of {size}")
        return note, data

def put(ip, file, path):
    data = Path(file).read_bytes()
    t = time.monotonic()
    call(ip, f"put {len(data)} {zlib.crc32(data):08x} {path}", data, timeout=60 + len(data) // 300_000)
    dt = time.monotonic() - t
    print(f"{path}: {len(data)} bytes, checksum ok, {len(data) / dt / 1e6:.1f} MB/s")

def wait_for(role, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        hit = find(0.5)
        if hit and hit[1] == role: return hit[0]
        time.sleep(0.2)
    return None

def follow(ip, out, seconds, shots=0, folder=None):
    """Copy the log until the game goes away. Returns why it ended."""
    cursor, start, silent, taken = 0, time.monotonic(), 0, 0
    while True:
        now = time.monotonic() - start
        if seconds and now > seconds: return "time limit"
        try:
            note, data = call(ip, f"log {cursor}", timeout=4)
            cursor, silent = int(note), 0
            out(data)
            if shots and now >= (taken + 1) * (seconds or 60) / (shots + 1):
                taken += 1
                (folder / f"shot_{taken:02d}_{now:05.1f}s.jpg").write_bytes(call(ip, "shot")[1])
        except Refused as e:
            if "unknown command" in str(e): return "ended"           # the agent answers again
            print(f"[pc] {e}", file=sys.stderr)
        except OSError:
            silent += 1
            if silent >= 8: return "no answer"
        time.sleep(0.5)

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command"); p.add_argument("args", nargs="*")
    p.add_argument("-f", "--follow", action="store_true")
    p.add_argument("--seconds", type=int, default=180); p.add_argument("--shots", type=int, default=0)
    p.add_argument("--get", action="append", default=[])
    a = p.parse_args(); c, r = a.command, a.args
    hit = find()
    if not hit: sys.exit("The Switch does not answer. Open 'Sonic 4 Dev' on it; both must be on the same Wi-Fi.")
    ip, role = hit
    show = lambda d: (sys.stdout.buffer.write(d), sys.stdout.buffer.flush())
    if c == "find": print(ip, role)
    elif c == "info": print(f"running: {role}"); show(call(ip, "info")[1])
    elif c == "ls": show(call(ip, "ls " + (r[0] if r else "."))[1])
    elif c == "get":
        target = Path(r[1] if len(r) > 1 else Path(r[0]).name)
        target.write_bytes(call(ip, "get " + r[0], timeout=60)[1]); print(target, target.stat().st_size)
    elif c == "put": put(ip, r[0], r[1] if len(r) > 1 else Path(r[0]).name)
    elif c == "run": print(call(ip, "run " + " ".join(r))[0])
    elif c == "stop": print(call(ip, "stop")[0])
    elif c == "log": follow(ip, show, 0) if a.follow else show(call(ip, "log 0")[1])
    elif c == "shot":
        target = Path(r[0] if r else "switch.jpg"); target.write_bytes(call(ip, "shot")[1]); print(target)
    elif c == "key": print(call(ip, f"key {r[0]} {r[2] if len(r) > 3 else 128} {r[3] if len(r) > 3 else 128} {r[1] if len(r) > 1 else 100}")[0])
    elif c == "pad": print(call(ip, "pad " + " ".join(r))[0])      # add left|right|pro; set N BUTTONS LX LY RX RY; remove N
    elif c == "touch": print(call(ip, f"touch {r[0]} " + " ".join(p if p.count(":") == 3 else f"{p}:{p}" for p in r[1:]))[0])
    elif c == "video":
        frames, start = [], time.monotonic()
        while time.monotonic() - start < float(r[0]): frames.append(call(ip, "shot")[1])
        rate = len(frames) / (time.monotonic() - start); target = r[1] if len(r) > 1 else "switch.mp4"
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "mjpeg", "-r", f"{rate:.2f}", "-i", "-", "-pix_fmt", "yuv420p", target], input=b"".join(frames), check=True)
        print(target, f"{len(frames)} frames, {rate:.1f}/s")
    elif c == "test":
        if role == "game": call(ip, "stop"); ip = wait_for("agent", 40) or sys.exit("The agent did not come back.")
        nro = Path(r[0]); folder = ROOT / "runs" / time.strftime("%Y%m%d-%H%M%S"); folder.mkdir(parents=True)
        elf = nro.with_suffix(".elf")
        if elf.exists(): os.link(elf, folder / elf.name) if elf.stat().st_dev == folder.stat().st_dev else None
        put(ip, nro, nro.name)
        (folder / "info.txt").write_bytes(call(ip, "info")[1])
        call(ip, f"run {nro.name} {' '.join(r[1:])}")
        game = wait_for("game", 30)
        log = open(folder / "live.log", "wb")
        def out(d): log.write(d); log.flush(); show(d)
        why = follow(game, out, a.seconds, a.shots, folder) if game else "the game never answered"
        if why == "time limit": call(game, "stop")
        back = wait_for("agent", 40)
        print(f"\n[pc] end: {why}; agent {'is back' if back else 'did NOT come back'}")
        for path in (["game/sonic4.log"] + a.get) if back else []:
            try: (folder / Path(path).name).write_bytes(call(back, "get " + path, timeout=60)[1])
            except Refused as e: print(f"[pc] {path}: {e}")
        print("[pc]", folder)
        sys.exit(0 if back and why == "ended" else 1)
    else: p.error("unknown command")

if __name__ == "__main__":
    try: main()
    except Refused as e: sys.exit(str(e))
