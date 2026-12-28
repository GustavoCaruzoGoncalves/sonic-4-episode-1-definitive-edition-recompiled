#!/usr/bin/env python3
"""The Android texts of the touch options as a C table: make_strings.py RES OUT"""
import json, re, sys
import xml.etree.ElementTree as ET
from pathlib import Path
res, out = Path(sys.argv[1]), Path(sys.argv[2])
NAMES = "title layout dpad analog jump time back pause super opacity one edit edit_hint reset done".split()
rows = []
for folder in sorted(res.glob("values*")):
    file = folder / "strings.xml"
    if not file.exists(): continue
    text = {e.get("name"): "".join(e.itertext()) for e in ET.parse(file).getroot() if e.tag == "string"}
    if "touch_title" not in text: continue
    code = folder.name[7:].replace("-r", "-") or "en"
    values = []
    for n in NAMES:
        t = re.sub(r"\\(['\"@?])", r"\1", text["touch_" + n]).replace("\\n", "\n")
        if n in ("opacity", "one"):
            before, after = t.split("%1$d")
            values += [before.replace("%%", "%"), after.replace("%%", "%")]
        else: values.append(t)
    rows.append((code, values))
assert any(c == "en" for c, _ in rows) and len({len(v) for _, v in rows}) == 1
out.write_text("static const struct { const char* code; const char* text[NX_L_TEXTS]; } STRINGS[] = {\n" +
               "".join('{"%s", {%s}},\n' % (c, ", ".join(json.dumps(v, ensure_ascii=False) for v in vs)) for c, vs in rows) + "};\n")
