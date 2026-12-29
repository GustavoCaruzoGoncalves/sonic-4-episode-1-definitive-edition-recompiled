#!/usr/bin/env python3
"""Draws every trophy notification in the 16 launcher languages.

SONIC4_TROPHY_TRP names the player's TROPHY.TRP; without it the test is skipped.
An optional argument is a folder that receives the pictures (<language>.ppm)."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
project = root.parents[4]
trp = os.environ.get("SONIC4_TROPHY_TRP", "")
if os.name == "nt" or not os.path.isfile(trp):
    print("SKIP: SONIC4_TROPHY_TRP is not set")
    raise SystemExit(0)
LANGS = "pt-BR pt-PT en es fr de it ja ko zh-CN zh-TW ru nl pl tr uk".split()
failed = []
with tempfile.TemporaryDirectory(prefix="trophy-text-") as tmp:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tmp)
    binary = Path(tmp) / "test"
    net = root / "libs/network"
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2", "-UNDEBUG", "-Wall", "-Wextra",
                    f"-I{root / 'include'}", f"-I{net}", str(net / "tests/test_trophy_text.c"),
                    str(net / "trophy_pack.c"), str(net / "tests/stb_image_impl.c"), "-lm", "-o", str(binary)],
                   check=True)
    for lang in LANGS:
        texts = json.loads((project / f"l10n/catalog/{lang}.json").read_text(encoding="utf-8"))
        table = Path(tmp) / f"{lang}.txt"
        table.write_text("".join(f"{k}\t{v}\n" for k, v in texts.items() if k.startswith(("trophy.", "motion."))), encoding="utf-8")
        font = f"cjk-{lang}-regular.otf" if lang in ("ja", "ko", "zh-CN", "zh-TW") else "body.ttf"
        env = dict(os.environ, SONIC4_LANG=lang, SONIC4_L10N_TEXT=str(table), SONIC4_TROPHY_ANIM="0",
                   SONIC4_FONT=str(project / "l10n/fonts" / font))
        extra = project / f"launcher/data/trophy_{lang}.json"
        if extra.is_file():
            env["SONIC4_TROPHY_SUPPLEMENTARY"] = str(extra)
        r = subprocess.run([str(binary), trp, lang, str(out / f"{lang}.ppm")], env=env, capture_output=True,
                           text=True, timeout=30)
        bad = [l for l in r.stderr.splitlines() if "[l10n]" in l or "ERROR" in l or "ssert" in l]
        if r.returncode or bad:
            failed.append(lang)
        print(f"{lang}: {'FAIL ' + ' | '.join(bad) if r.returncode or bad else '12 notifications drawn'}")
raise SystemExit(f"failed: {failed}" if failed else 0)
