#!/usr/bin/env python3
"""Static audit of the trophy texts: 16 languages x 12 trophies = 192 rows.

Checks, per row: source, id, encoding, limits of the C runtime, placeholders,
stray scripts, and that the detail still names what the game code really tests
(CONDITIONS). It cannot judge style: that was read by a person or model and is
recorded in INDEPENDENT_AUDIT.md. Runtime behaviour is tools/test_trophies.py.
"""
import argparse, csv, json, os, re, struct, sys, unicodedata
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "launcher/data"
NATIVE = {"ja": 0, "en": 1, "fr": 2, "es": 3, "de": 4, "it": 5}
LIMIT = {"name": 127, "detail": 255}  # bytes: TROPHY_PACK_NAME / _DETAIL minus NUL

# id: (condition found in the game code, tokens every translation must keep)
CONDITIONS = {
    0: ("result screen of stage 0 (Splash Hill Zone Act 1)", [r"SPLASH HILL", r"1"]),
    1: ("any boss defeated", []),
    2: ("a Chaos Emerald touched in a Special Stage and the stage finished", []),
    3: ("1000 enemies defeated, counted across sessions", [r"1[.,\s\u00a0\u202f]?000"]),
    4: ("goal reached as Super Sonic in all 12 regular acts", [r"S[uü]per Sonic|スーパーソニック|슈퍼 소닉|超级索尼克|超級索尼克|超音速|Супер[- ]?Соник\w*|Супер[- ]?Сонік\w*"]),
    5: ("staff roll reached from the game", []),
    6: ("score and time uploaded for every stage", []),
    7: ("Special Stage 1 cleared with every ring", [r"1"]),
    8: ("99 or more lives on the HUD", [r"99"]),
    9: ("seventh Chaos Emerald obtained", []),
    10: ("stage 0 in at most 1:00.00, not resumed from a checkpoint", [r"SPLASH HILL", r"1"]),
    11: ("E.G.G. Station finished with no damage, not resumed from a checkpoint", [r"E\.G\.G\. STATION"]),
}
SCRIPTS = {"ja": {"HIRAGANA", "KATAKANA", "CJK", "KATAKANA-HIRAGANA"}, "ko": {"HANGUL"}, "zh-CN": {"CJK"}, "zh-TW": {"CJK"}, "ru": {"CYRILLIC"}, "uk": {"CYRILLIC"}}
ONLY_RU, ONLY_UK = "ыэъё", "іїєґ"

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("--trp", default=os.environ.get("SONIC4_TROPHY_TRP") or str(Path.home() / ".local/share/Sonic4Recomp/Games/NPEB00153/Prepared/runtime_disc_root/PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP"))
ap.add_argument("--out", default=str(ROOT / "docs/trophy-i18n-audit"))
args = ap.parse_args()
if not Path(args.trp).is_file():
    sys.exit(f"TRP not found: {args.trp}")
trp = Path(args.trp).read_bytes()
entries = {}
for i in range(struct.unpack_from(">I", trp, 16)[0]):
    name, off, size = struct.unpack_from(">32sQQ", trp, 64 + i * 64)
    entries[name.rstrip(b"\0").decode()] = trp[off : off + size]

src = (ROOT / "launcher/src/i18n.rs").read_text(encoding="utf-8")
languages = re.findall(r'\("([^"]+)",\s*"([^"]+)"\)', re.search(r"pub fn supported_languages\(\).*?&\[(.*?)\]\s*\}", src, re.S)[1])
global_problems = []


def native(lang):
    text = entries["TROP_%02d.SFM" % NATIVE[lang]].rstrip(b"\0").decode("utf-8")
    root = ElementTree.fromstring(text[text.index("<trophyconf") :])
    return [(int(t.get("id")), t.findtext("name"), t.findtext("detail")) for t in root.iter("trophy")]


def supplement(lang):
    d = json.loads((DATA / f"trophy_{lang}.json").read_text(encoding="utf-8"))
    if d.get("language", d.get("target_lang")) != lang:
        global_problems.append(f"{lang}: wrong language field")
    for t in d["trophies"]:
        if set(t) != {"id", "name", "detail"}:
            global_problems.append(f"{lang} #{t.get('id')}: keys {sorted(t)}")
    return [(t["id"], t["name"], t["detail"]) for t in d["trophies"]]


rows = []
english = {i: (n, d) for i, n, d in native("en")}
for lang, label in languages:
    listed = native(lang) if lang in NATIVE else supplement(lang)
    if [t[0] for t in listed] != list(range(12)):
        global_problems.append(f"{lang}: ids {[t[0] for t in listed]}")
    if len({t[1] for t in listed}) != 12 or len({t[2] for t in listed}) != 12:
        global_problems.append(f"{lang}: repeated name or detail")
    for tid, name, detail in listed:
        bad, notes = [], []
        for field, text in (("name", name), ("detail", detail)):
            if not text or not text.strip():
                bad.append(f"empty {field}")
                continue
            if text != text.strip():
                (notes if lang in NATIVE else bad).append(f"outer space in {field}")
            if "??" in text or "\ufffd" in text or re.search(r"[{}]|%[sd]", text):
                bad.append(f"placeholder or broken text in {field}")
            if unicodedata.normalize("NFC", text) != text:
                bad.append(f"{field} is not NFC")
            if len(text.encode()) > LIMIT[field]:
                bad.append(f"{field} longer than {LIMIT[field]} bytes")
            used = {unicodedata.name(c, "?").split()[0].split("-")[0] for c in text if c.isalpha()} - {"LATIN", "FULLWIDTH", "HALFWIDTH", "FEMININE", "MASCULINE"}
            if used - {s.split("-")[0] for s in SCRIPTS.get(lang, set())}:
                bad.append(f"unexpected script in {field}: {sorted(used)}")
            if lang == "ru" and set(text.lower()) & set(ONLY_UK) or lang == "uk" and set(text.lower()) & set(ONLY_RU):
                bad.append(f"Russian/Ukrainian letters mixed in {field}")
        plain = unicodedata.normalize("NFKC", detail or "")
        if lang not in NATIVE:
            bad += [f"detail lost /{t}/" for t in CONDITIONS[tid][1] if not re.search(t, plain)]
            if (name, detail) == english[tid]:
                bad.append("untranslated")
        rows.append({"language_code": lang, "language_name": label, "trophy_id": tid, "name": name, "detail": detail,
                     "source": "TROP_%02d.SFM" % NATIVE[lang] if lang in NATIVE else f"trophy_{lang}.json",
                     "real_condition": CONDITIONS[tid][0], "problems": "; ".join(bad), "notes": "; ".join(notes),
                     "static_result": "FAIL" if bad else "PASS"})
failures = [r for r in rows if r["problems"]]
if len(rows) != 192:
    global_problems.append(f"{len(rows)} rows instead of 192")
out = Path(args.out)
out.mkdir(parents=True, exist_ok=True)
(out / "static-matrix.json").write_text(json.dumps({"scope": "static checks only", "rows_total": len(rows), "failures": len(failures), "global_problems": global_problems, "rows": rows}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
with (out / "static-matrix.csv").open("w", encoding="utf-8", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0]))
    w.writeheader()
    w.writerows(rows)
print(f"languages={len(languages)} rows={len(rows)} failures={len(failures)} global_problems={len(global_problems)}")
for r in failures:
    print("FAIL", r["language_code"], r["trophy_id"], r["problems"], "|", r["detail"])
print("\n".join(global_problems))
sys.exit(bool(failures or global_problems))
