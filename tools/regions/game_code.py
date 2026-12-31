#!/usr/bin/env python3
"""The code of the game for the Windows and Android runtimes, from its executable.

    game_code.py --elf EBOOT.elf --out DIR [--region NPUB30127] [--android]

Writes DIR/boot (PPU) and DIR/spu/aot (SPU). Without --region: the EU edition, compared with the
hashes of the tested build. With it: the edition of runtime/regions/<title id>.json; its boot
selection is the EU one moved to its addresses. --android: for Android and the Switch, where
a debug trap of the game is passed over, as in the code those builds have always used. Linux has its own generator (scripts/build-linux.sh).
docs/REGIONS.md
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]
NATIVE = REPO / "runtime/windows/ps3-native"          # Android has the same generator
EU = REPO / "runtime/windows/sonic4"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def check(folder, group, expected):
    # The recorded hashes come from Windows, where text files end lines with CRLF.
    for name, want in expected.items():
        data = (folder / name).read_bytes().replace(b"\r\n", b"\n")
        if want not in (sha(data), sha(data.replace(b"\n", b"\r\n"))):
            sys.exit(f"ERROR: {group}/{name} does not match the tested build")
    print(f"  ok  {group}")


def spu_image(data, image):
    """The sound program is the same in every edition, at another place of the file."""
    at = image["offset"]
    while at != -1:
        part = data[at:at + image["size"]]
        if sha(part) == image["sha256"]:
            return part
        at = data.find(b"\x7fELF", 1 if at == image["offset"] else at + 1)
    sys.exit("ERROR: the SPU image is not in this executable")


def pass_over_traps(boot):
    """guard_sources() makes a stop of each trap, and declares the function that stops."""
    stop = re.compile(r'\{ fprintf\(stderr, "\[native-blocked\] unsupported PPU lowering: (trap: [^"]*?)\\n"\); fflush\(stderr\); ps3_native_stop\(\); \}')
    declared = re.compile(r'\A#ifdef __cplusplus\nextern "C" \[\[noreturn\]\] void ps3_native_stop\(void\);\n#else\n.*\n#endif\n')
    for f in sorted(boot.glob("ppu_recomp_boot*.cpp")):
        text = f.read_text(encoding="utf-8")
        new = stop.sub(lambda m: f"/* {json.loads(chr(34) + m[1] + chr(34))} */;", text)
        if "ps3_native_stop();" not in new:
            new = declared.sub("", new)
        if new != text:
            f.write_text(new, encoding="utf-8", newline="\n")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--region", default="")
    p.add_argument("--android", action="store_true")
    a = p.parse_args()
    want = json.loads((EU / "expected_hashes.json").read_text())
    region = REPO / f"runtime/regions/{a.region}.json" if a.region else None
    if region and not region.is_file():
        sys.exit(f"ERROR: no address map for {a.region} in runtime/regions")
    elf_sha = json.loads(region.read_text())["elf_sha256"] if region else want["elf_sha256"]
    data = a.elf.read_bytes()
    if sha(data) != elf_sha:
        sys.exit(f"ERROR: this is not the game ELF of {a.region or 'the EU edition (NPEB00153) 1.00'}")

    cache = a.out / "ppu-cache"
    code = subprocess.run([sys.executable, NATIVE / "src/ps3native/cli.py", "prepare", a.elf, "--cache", cache],
                          stdout=subprocess.DEVNULL).returncode
    if code not in (0, 3):  # 3: code generated, native build still pending
        sys.exit(f"ERROR: ps3-native prepare failed ({code})")
    gen = next(d for d in cache.iterdir() if (d / "ppu_recomp.c").exists()
               and json.loads((d / "receipt.json").read_text())["key"]["input_sha256"] == elf_sha)
    selection = EU / "boot_selection.json"
    if region:
        moved = gen / "boot_selection.json"
        subprocess.run([sys.executable, REPO / "tools/regions/region_sources.py", "--map", region, "--selection", selection,
                        "--functions", gen / "input.functions.json", "--imports", gen / "input.imports.json", "--out", moved], check=True)
        selection = moved
    else:
        check(gen, "ppu", want["ppu"])
    sys.path.insert(0, str(NATIVE / "src"))
    from ps3native.boot_subset import select_boot
    s = json.loads(selection.read_text())
    select_boot(str(gen), s["entry"], limit=len(s["selected"]), seeds=s["selected"])
    if not region:
        check(gen / "boot", "boot", want["boot"])
    if a.android:
        pass_over_traps(gen / "boot")

    spu = a.out / "spu"
    shutil.rmtree(spu, ignore_errors=True)
    spu.mkdir()
    (spu / "cri_sr.elf").write_bytes(spu_image(data, want["spu_image"]))
    subprocess.run([sys.executable, NATIVE / "external/ps3recomp/tools/build_spu_workloads.py", "--input", spu / "cri_sr.elf",
                    "--lifted", spu / "aot", "--out", spu / "aot/spu_workloads.c",
                    "--register-fn", "cri_spu_register", "--constructor"], check=True, stdout=subprocess.DEVNULL)
    check(spu / "aot", "spu", want["spu"])
    link = a.out / "boot"
    if link.is_symlink():
        link.unlink()
    os.symlink((gen / "boot").resolve(), link)


if __name__ == "__main__":
    main()
