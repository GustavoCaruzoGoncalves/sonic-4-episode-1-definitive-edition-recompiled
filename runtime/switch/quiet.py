"""The runtime asks at every step whether one of its many diagnostics is on: a static that holds
the answer of getenv, read and tested each time, dozens for one transfer of the sound program.
Nothing on the console sets them, so in a copy of the file each becomes the constant it would
have been, and the compiler drops what hangs on it. Only these exact forms are touched, and no
name that appears anywhere in the program for the console or its launcher."""
import re
from pathlib import Path

FORMS = [
    # static int s_x = -1; if (s_x < 0) s_x = getenv("NAME") ? 1 : 0;
    re.compile(r'static (?:int|long|int64_t) (\w+)\s*=\s*-1;\s*if \(\1 < 0\)\s*\1 = getenv\("(\w+)"\) \? 1 : 0;'),
    # static int s_x = -1; if (s_x < 0) { const char* e = getenv("NAME"); s_x = e ? ... : 0; }
    re.compile(r'static (?:int|long|int64_t) (\w+)\s*=\s*-1;\s*if \(\1 < 0\)\s*\{\s*const char\* e = getenv\("(\w+)"\);\s*\1 = e(?: && \*e)? \? [^;:]+ : 0;\s*(?:if \(e && !\1\) \1 = 1;\s*)?\}'),
    # static int64_t bt=-2; if (bt==-2){ const char* e=getenv("NAME"); bt=e?1:0; }
    re.compile(r'static (?:int|long|int64_t) (\w+)\s*=\s*-2;\s*if \(\1\s*==\s*-2\)\s*\{\s*const char\*\s*e\s*=\s*getenv\("(\w+)"\);\s*\1\s*=\s*e\s*\?\s*1\s*:\s*0;\s*\}'),
]

def quiet(source, folder, used):
    text = Path(source).read_text(errors="surrogateescape")
    gone, kept = [], set()
    def one(m):
        if m[2] in used: kept.add(m[2]); return m[0]
        gone.append(m[2])
        return f"enum {{ {m[1]} = 0 }};" + "\n" * m[0].count("\n")      # line numbers stay
    for f in FORMS: text = f.sub(one, text)
    out = Path(folder) / Path(source).name
    if not out.exists() or out.read_text(errors="surrogateescape") != text:
        out.parent.mkdir(parents=True, exist_ok=True); out.write_text(text, errors="surrogateescape")
    return out, gone, sorted(kept)

def names_in(*roots):
    """Every word in capitals in these sources: more than the variables they set, never less."""
    out = set()
    for r in roots:
        for f in ([r] if r.is_file() else r.rglob("*")):
            if f.is_file() and f.suffix in (".c", ".cpp", ".h", ".py", ".sh", ".rs", ".env", ".toml", ".json") and "target" not in f.parts:
                out |= set(re.findall(r"\b[A-Z][A-Z0-9]+(?:_[A-Z0-9]+)+\b", f.read_text(errors="replace")))
    return out
