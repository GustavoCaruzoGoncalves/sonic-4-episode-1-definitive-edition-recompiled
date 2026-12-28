#!/usr/bin/env python3
"""Build nx_devlink.c for the PC and check it through scripts/switch_dev.py's own calls."""
import importlib.util, os, secrets, socket, subprocess, sys, tempfile, time, zlib
from pathlib import Path
here = Path(__file__).resolve().parent
work = Path(tempfile.mkdtemp()); sd = work / "sd"; sd.mkdir()
(work / "host.c").write_text('''
#include "nx_devlink.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static size_t info(char* o, size_t n) { return (size_t)snprintf(o, n, "host\\n"); }
static size_t shot(void* o, size_t n) { memset(o, 7, n); return n; }
static size_t logs(uint64_t* c, char* o, size_t n) { static const char t[] = "0123456789"; size_t k = *c < 10 ? 10 - *c : 0; memcpy(o, t + *c, k); *c += k; return k; }
static int run(const char* p, const char* a) { printf("run %s [%s]\\n", p, a); fflush(stdout); return 0; }
static int stop(void) { puts("stop"); fflush(stdout); return 0; }
static int touch(unsigned ms, const float (*p)[4], int n) { printf("touch %u %d %.0f %.0f\\n", ms, n, p[n - 1][0], p[n - 1][3]); fflush(stdout); return 0; }
int main(int c, char** v) { nx_devlink_app a = { "game", v[1], info, shot, logs, run, stop, NULL, touch }; if (!nx_devlink_open(&a)) return 3; for (;;) if (nx_devlink_poll(1000) < 0) return 4; }
''')
subprocess.run(["cc", "-g", "-fsanitize=address,undefined", "-Wall", "-Wextra", "-D_GNU_SOURCE", f"-I{here.parent}", work / "host.c", here.parent / "nx_devlink.c", "-lz", "-o", work / "host"], check=True)
spec = importlib.util.spec_from_file_location("sd", here.parents[3] / "scripts/switch_dev.py"); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
m.ROOT = work; m.CACHE = work / "address"
token = secrets.token_hex(16)
(work / "dev.token").write_text(token); 
assert subprocess.run([work / "host", sd]).returncode == 3, "must refuse to listen without a token"
(sd / "dev.token").write_text(token + "\n"); (sd / "sonic4-probe.nro").write_bytes(b"first")
host = subprocess.Popen([work / "host", sd], stdout=subprocess.PIPE, text=True)
ip = "127.0.0.1"; time.sleep(0.3); done = 0
def refused(command, body=None):
    global done
    try: m.call(ip, command, body)
    except m.Refused: done += 1; return
    raise SystemExit(f"accepted: {command}")
def ok(value): 
    global done
    assert value; done += 1
try:
    ok(m.ask(ip) == (ip, "game"))
    ok(m.call(ip, "info") == ("game", b"host\n"))
    a, b = os.urandom(3_000_001), os.urandom(700_000)
    m.call(ip, f"put {len(a)} {zlib.crc32(a):x} game/sub dir/x.bin", a); ok((sd / "game/sub dir/x.bin").read_bytes() == a)
    m.call(ip, f"put {len(b)} {zlib.crc32(b):x} game/sub dir/x.bin", b)
    ok(m.call(ip, "get game/sub dir/x.bin")[1] == b and (sd / "game/sub dir/x.bin.prev").read_bytes() == a)
    refused(f"put {len(a)} 1234 game/sub dir/x.bin", a); ok((sd / "game/sub dir/x.bin").read_bytes() == b)
    m.call(ip, "put 0 0 empty", b""); ok((sd / "empty").stat().st_size == 0)
    for path in ("../x", "/etc/x", "sdmc:/x", "a/../../x", "sonic4-probe.nro", "SONIC4-PROBE.NRO", "dev.token", "report.txt", "."): refused(f"put 1 {zlib.crc32(b'a'):x} {path}", b"a")
    ok((sd / "sonic4-probe.nro").read_bytes() == b"first")
    for path in ("../host", "/etc/passwd", "dev.token", "game", "missing"): refused("get " + path)
    ok(b"f 5 sonic4-probe.nro\n" in m.call(ip, "ls .")[1]); refused("ls ../"); refused("nonsense"); refused("key 1"); refused("touch 5"); refused("touch 99999 1:2:3:4"); refused("touch 5 1:2:3"); refused("touch 5 1:2:3:4x"); refused("touch 5 1:2:3:nan"); refused("touch 5" + " 1:2:3:4" * 17); ok(m.call(ip, "touch 50 1:2:3:4 9:8:7:6")[0] == "touch")
    ok(m.call(ip, "log 0") == ("10", b"0123456789")); ok(m.call(ip, "log 10") == ("10", b""))
    ok(len(m.call(ip, "shot")[1]) == 0x80000)
    ok(m.call(ip, "run sonic4-probe.nro --x 1")[0] == "starting"); refused("run ../host"); refused("run missing.nro")
    for bad in ("", token[:-1], token + "0", "x" * 32):
        (work / "dev.token").write_text(bad); refused("info")
    (work / "dev.token").write_text(token)
    s = socket.create_connection((ip, m.PORT)); s.sendall(f"{token} put 1000 0 cut.bin\nabc".encode()); s.close(); time.sleep(0.3)
    ok(not (sd / "cut.bin").exists() and not (sd / "cut.bin.part").exists())
    s = socket.create_connection((ip, m.PORT)); s.sendall(b"A" * 5000); s.close()
    m.call(ip, "stop"); ok(host.poll() is None)
finally:
    host.terminate(); text = host.communicate()[0]
ok("sonic4-probe.nro [--x 1]" in text and "stop" in text)
print(f"{done} checks passed")
