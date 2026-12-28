#!/usr/bin/env python3
"""Build and run every host-side trophy check for the Linux runtime.

unit/integration  C tests in libs/network/tests (ASan + UBSan).
simulation        the game's own trophy conditions, taken from the lifted PPU
                  code, executed over synthetic state (trophy_condition_harness.c).

None of this is gameplay. Game files are never copied into the repository; what
needs a missing file is reported as SKIP, not as a pass.
"""
import argparse, json, os, re, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
PS3 = ROOT / "runtime/linux/ps3-native/external/ps3recomp"
NET = PS3 / "libs/network"
GAME = Path.home() / ".local/share/Sonic4Recomp/Games/NPEB00153/Prepared"
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("--trp", default=os.environ.get("SONIC4_TROPHY_TRP") or str(GAME / "runtime_disc_root/PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP"))
ap.add_argument("--elf", default=str(GAME / "self/EU_Retail.ELF"))
ap.add_argument("--lifted", default=str(ROOT / "build/linux-aot/ppu-gen/ppu_recomp.c"))
ap.add_argument("--cards", help="also write the real notification cards as PPM files into this directory")
ap.add_argument("--log", help="write the full simulation log to this file")
args = ap.parse_args()

CC, CXX = os.environ.get("CC", "clang"), os.environ.get("CXX", "clang++")
SAN = ["-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
INC = ["-I", str(PS3), "-I", str(PS3 / "include")]
COMMON = [NET / "trophy_pack.c", NET / "tests/stb_image_impl.c"]
OVERLAY = NET / "trophy_overlay.c"
TESTS = {
    "test_trophy_pack": [*COMMON, OVERLAY],
    "test_trophy_start": [*COMMON, OVERLAY],
    "test_trophy_registration": [*COMMON, OVERLAY, PS3 / "libs/system/cellSysutil.c"],
    "test_trophy_unlock": COMMON,  # includes trophy_overlay.c to look at its queue
}
ROOTS = "0012B178 0012B270 0012B528 0012AF1C 0012AF50 0012B508 0012B05C 0012AF60 0012AF98 0012B470 0012AF68 0012B444 0012B348 0012B308".split()


def sh(cmd, **kw):
    return subprocess.run([str(c) for c in cmd], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kw)


def lift(out):
    """Copy the dispatcher, the checks and what they call out of the lifted code."""
    src = Path(args.lifted).read_text()
    defs = {m[1]: m[0] for m in re.finditer(r"^void func_([0-9A-F]{8})\(ppu_context\* ctx\) \{\n.*?^\}\n", src, re.M | re.S)}
    prelude = src[: re.search(r"^void func_[0-9A-F]{8}\(ppu_context\* ctx\) \{", src, re.M).start()]
    seen, todo = [], list(ROOTS)
    while todo:
        f = todo.pop(0)
        if f in seen or f == "001F8150":
            continue
        seen.append(f)
        todo += re.findall(r"func_([0-9A-F]{8})\(ctx\)", defs[f])
    body = "\n".join(defs[f] for f in seen)
    table = "".join(f"case 0x{f}u: func_{f}(ctx); return;\n" for f in seen)
    mem = "".join(
        f"uint{b}_t (vm_read{b})(uint64_t a){{uint{b}_t v;memcpy(&v,vm_base+(uint32_t)a,{b//8});return {'v' if b == 8 else f'__builtin_bswap{b}(v)'};}}\n"
        f"void (vm_write{b})(uint64_t a,uint{b}_t v){{{'' if b == 8 else f'v=__builtin_bswap{b}(v);'}memcpy(vm_base+(uint32_t)a,&v,{b//8});}}\n"
        for b in (8, 16, 32, 64))
    undef = "".join(f"#undef vm_{op}{b}\n" for op in ("read", "write") for b in (8, 16, 32, 64))
    out.write_text(prelude + "\n#include <stdlib.h>\n#include <stdio.h>\n" + body + undef + 'extern "C" {\n' + mem +
        """PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
int vm_inline_ok, vm_inline_st_ok;
uint32_t ppu_hle_inject_base, g_barrier_sync_watch, g_null_sweep_hi;
const unsigned char* g_spu_coh_bits;
void sim_request(ppu_context*);
void sim_dispatch(ppu_context* ctx) { func_0012B178(ctx); DRAIN_TRAMPOLINE(ctx); }
void sim_enemy_defeated(ppu_context* ctx) { func_0012B270(ctx); DRAIN_TRAMPOLINE(ctx); }  // tail-calls the dispatcher
void ps3_indirect_call(ppu_context* ctx) { switch ((uint32_t)ctx->ctr) {
""" + table + """default: fprintf(stderr, "unexpected indirect call %08x\\n", (uint32_t)ctx->ctr); abort(); } }
}
void func_001F8150(ppu_context* ctx) { sim_request(ctx); }
""")
    return len(seen)


NATIVE = {"ja": 0, "en": 1, "fr": 2, "es": 3, "de": 4, "it": 5}


def expected_texts(lang):
    """What a language must show, read with parsers independent of the C ones."""
    if lang not in NATIVE:
        data = json.loads((ROOT / f"launcher/data/trophy_{lang}.json").read_text(encoding="utf-8"))
        return {t["id"]: (t["name"], t["detail"]) for t in data["trophies"]}
    trp = Path(args.trp).read_bytes()
    for i in range(struct.unpack_from(">I", trp, 16)[0]):
        name, off, size = struct.unpack_from(">32sQQ", trp, 64 + i * 64)
        if name.rstrip(b"\0") == b"TROP_%02d.SFM" % NATIVE[lang]:
            text = trp[off : off + size].rstrip(b"\0").decode("utf-8")
            root = ElementTree.fromstring(text[text.index("<trophyconf") :])
            return {int(t.get("id")): (t.findtext("name"), t.findtext("detail")) for t in root.iter("trophy")}


def compare_texts(out):
    got = {}
    for line in out.splitlines():
        if line.startswith("TEXT\t"):
            _, lang, tid, name, detail = line.split("\t")
            got.setdefault(lang, {})[int(tid)] = (name, detail)
    bad = [f"{lang} #{i}: runtime {texts.get(i)} != source {want}"
           for lang, texts in got.items() for i, want in expected_texts(lang).items() if tuple(x.strip() for x in texts.get(i, ("", ""))) != tuple(x.strip() for x in want)]
    pairs = sum(map(len, got.values()))
    if pairs != 192:
        bad.append(f"{pairs} texts instead of 192")
    return ("FAIL", "\n".join(bad)) if bad else ("PASS", "192/192 texts resolved by the C runtime equal their source (SFM or JSON)")


def unit(name, tmp):
    exe = tmp / name
    # cellSysutil.c pulls in half the runtime; only section GC can drop it, and ASan defeats that.
    flags = ["-O1", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections"] if name == "test_trophy_registration" else SAN
    r = sh([CC, "-std=gnu17", *flags, *INC, NET / f"tests/{name}.c", *TESTS[name], "-lm", "-lpthread", "-o", exe])
    if r.returncode:
        return name, "FAIL", r.stdout
    env = {k: v for k, v in os.environ.items() if not k.startswith("SONIC4_TROPHY")}
    env |= {"SONIC4_TROPHY_TRP": args.trp, "TROPHY_DATA_DIR": str(ROOT / "launcher/data")}
    if args.cards:
        Path(args.cards).mkdir(parents=True, exist_ok=True)
        env["TROPHY_CARD_DIR"] = str(Path(args.cards).resolve())
    # Apart from each other: the notification log would land inside a TEXT line.
    r = subprocess.run([str(exe)], env=env, cwd=tmp, text=True, capture_output=True)
    r.stdout = r.stderr + r.stdout
    if r.returncode or "SKIP" in r.stdout:
        return name, "FAIL" if r.returncode else "SKIP", r.stdout
    if name == "test_trophy_pack":
        return name, *compare_texts(r.stdout)
    return name, "PASS", r.stdout


def simulation(tmp):
    name = "game_conditions (simulation)"
    missing = [p for p in (args.trp, args.elf, args.lifted) if not Path(p).is_file()]
    if missing:
        return name, "SKIP", "missing " + ", ".join(missing)
    n = lift(tmp / "lifted.cpp")
    inc = ["-I", Path(args.lifted).parent, "-I", PS3 / "runtime/ppu"]
    for cmd in ([CXX, "-x", "c++", "-std=gnu++17", "-O1", "-g", "-w", *INC, *inc, "-c", tmp / "lifted.cpp", "-o", tmp / "lifted.o"],
                [CC, "-std=gnu17", *SAN, "-w", *INC, ROOT / "tools/trophy_condition_harness.c", tmp / "lifted.o", *COMMON, "-lm", "-lpthread", "-lstdc++", "-o", tmp / "sim"]):
        r = sh(cmd)
        if r.returncode:
            return name, "FAIL", r.stdout
    r = subprocess.run([str(tmp / "sim"), args.elf], text=True, capture_output=True, cwd=tmp, env={**os.environ, "SONIC4_TROPHY_TRP": args.trp, "SONIC4_TROPHY_LANG": "en"})
    r.stdout += "\n".join(l for l in r.stderr.splitlines() if not l.startswith("[trophy]"))
    lines = [l for l in r.stdout.splitlines() if l.startswith(("RESULT", "SUMMARY", "life cycle", "=="))]
    if args.log:
        Path(args.log).write_text("\n".join(lines) + "\n")
    bad = [l for l in lines if not l.startswith("RESULT\tPASS")]
    return name, "FAIL" if r.returncode else "PASS", f"{n} lifted functions\n" + "\n".join(bad if lines else [r.stdout[-3000:]])


with tempfile.TemporaryDirectory(prefix="trophies-") as t:
    tmp = Path(t)
    with ThreadPoolExecutor() as ex:
        jobs = [ex.submit(unit, n, tmp) for n in TESTS] + [ex.submit(simulation, tmp)]
        results = [j.result() for j in jobs]
for name, state, out in results:
    print(f"{state}  {name}")
    print("\n".join("      " + l for l in (out.strip().splitlines()[-25:] if state == "FAIL" else out.strip().splitlines()[-3:])))
sys.exit(any(s == "FAIL" for _, s, _ in results))
