"""The graphics driver's own C files (NVK and Mesa's Vulkan runtime) compiled with the game's
compiler and profile. Read from the driver's build.ninja: which files make up libnvk.a and with
which definitions. The objects go on the game's command line, so that part of libvulkan.a is not
used; what is not C here (generated class dumps apart) keeps the object of the driver's build."""
import re, shlex
from pathlib import Path

def objects(builddir, dkp):
    """[(source or None, object of the driver's build, definitions and include folders)]"""
    text = (builddir / "build.ninja").read_text().replace("$\n", "")
    members = re.search(r"^build src/nouveau/vulkan/libnvk\.a: STATIC_LINKER (.*)$", text, re.M)[1].split(" | ")[0].split(" || ")[0].split()
    edges = {m[1]: (m[2], m[3]) for m in re.finditer(r"^build (\S+\.c\.o): c_COMPILER (\S+)[^\n]*\n(?: (?!ARGS)[^\n]*\n)* ARGS = ([^\n]*)", text, re.M)}
    out = []
    for o in members:
        src, args = edges.get(o, (None, ""))
        if src and "nv_push_cl" in src: src = None          # printing of commands, never called
        keep, words = [], iter(shlex.split(args.replace("/opt/devkitpro", str(dkp))))
        for w in words:
            if w in ("-isystem", "-include", "-I"): keep += [w, next(words)]
            elif w.startswith(("-I", "-D", "-U")): keep.append(w)
        out.append((src, builddir / o, " ".join(shlex.quote(k) for k in keep)))
    return out
