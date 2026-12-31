#!/usr/bin/env python3
"""Route selected lifted guest functions through the ultrawide hooks.

Reads a verified PPU AOT directory and writes copies of only the files that
hold a hooked function. The AOT directory itself is never modified, so its
recorded hashes stay valid. `void func_X(ctx)` becomes `func_X_original`, and a
new `func_X` calls `sonic4_uw_X(ctx, func_X_original)`.

Prints the files to compile, one per line, for CMake.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import sys

HOOKS_SOURCE = Path(__file__).with_name("guest_hooks.cpp")
HOOKS_SOURCES = (HOOKS_SOURCE, Path(__file__).parent.parent / "frame_timing" / "guest_hooks.cpp")


def hooked_functions(source: str) -> list[str]:
    """Every SONIC4_UW_HOOK(XXXXXXXX) in the hook sources, so the list has one home."""
    return re.findall(r"^SONIC4_UW_HOOK\(([0-9A-F]{8})\)", source, re.M)


def script_functions(text: str) -> list[tuple[str, str]]:
    """The functions that scripts of mods can hook: address and name (mods/functions.txt)."""
    return re.findall(r"^([0-9A-F]{8})\s+(\w+)", text, re.M)


def script_test(name: str, index: int, inner: str) -> str:
    """The function itself: one load and one branch before `inner` while no script has it."""
    return (
        'extern "C" unsigned char sonic4_script_on[256];\n'
        'extern "C" void sonic4_script_run(int index, ppu_context* ctx, void (*inner)(ppu_context*));\n'
        f"void func_{name}(ppu_context* ctx) {{ if (__builtin_expect(sonic4_script_on[{index}], 0)) "
        f"sonic4_script_run({index}, ctx, {inner}); else {inner}(ctx); }}\n"
    )


def script_table(scripts: list[tuple[str, str]]) -> str:
    rows = "".join(f'    {{ 0x{address}u, "{name}" }},\n' for address, name in scripts)
    return ("\nstruct script_function { uint32_t address; const char* name; };\n"
            'extern "C" const script_function sonic4_script_functions[];\n'
            f'extern "C" const script_function sonic4_script_functions[] = {{\n{rows}    {{ 0, 0 }}\n}};\n')


def rewrite(text: str, functions: list[str], scripts: list[str] | None = None) -> tuple[str, list[str]]:
    done = []
    scripts = scripts or []
    for name in [*functions, *(s for s in scripts if s not in functions)]:
        signature = f"void func_{name}(ppu_context* ctx) {{"
        count = text.count(signature)
        if count == 0:
            continue
        if count != 1:
            raise ValueError(f"func_{name} is defined {count} times")
        wrapper = f"static void func_{name}_original(ppu_context* ctx);\n"
        inner = f"func_{name}_original"
        if name in functions:
            wrapper = f'extern "C" void sonic4_uw_{name}(ppu_context* ctx, void (*original)(ppu_context*));\n' + wrapper
            inner = f"func_{name}_hooked" if name in scripts else f"func_{name}"
            storage = "static " if name in scripts else ""
            wrapper += f"{storage}void {inner}(ppu_context* ctx) {{ sonic4_uw_{name}(ctx, func_{name}_original); }}\n"
        if name in scripts:
            wrapper += script_test(name, scripts.index(name), inner)
        wrapper += f"static void func_{name}_original(ppu_context* ctx) {{"
        text = text.replace(signature, wrapper)
        done.append(name)
    return text, done


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--aot", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--hooks", type=Path, action="append", default=[],
                        help="another file with SONIC4_UW_HOOK lines, for features only some platforms have")
    parser.add_argument("--scripts", type=Path, help="the functions that scripts of mods can hook")
    args = parser.parse_args()

    functions = hooked_functions("".join(p.read_text(encoding="utf-8") for p in (*HOOKS_SOURCES, *args.hooks)))
    twice = sorted({f for f in functions if functions.count(f) > 1})
    if twice:
        print(f"guest hooks: hooked by more than one file: {', '.join(twice)}", file=sys.stderr)
        return 1
    scripts = script_functions(args.scripts.read_text(encoding="utf-8")) if args.scripts else []
    listed = [address for address, _ in scripts]
    if len(set(listed)) != len(listed) or len({n for _, n in scripts}) != len(scripts) or len(scripts) >= 256:
        print("guest hooks: the list for scripts repeats a line or is too long", file=sys.stderr)
        return 1
    missing = {*functions, *listed}
    args.out.mkdir(parents=True, exist_ok=True)
    sources = sorted([*args.aot.glob("*.cpp"), *args.aot.glob("*.c")])
    for path in sources:
        text = path.read_text(encoding="utf-8")
        text, done = rewrite(text, functions, listed)
        if listed and listed[0] in done:
            text += script_table(scripts)
        if not done:
            print(path.as_posix())
            continue
        missing -= set(done)
        target = args.out / path.name
        if not target.exists() or target.read_text(encoding="utf-8") != text:
            target.write_text(text, encoding="utf-8", newline="\n")
        print(target.as_posix())
    if missing:
        print(f"ultrawide hooks: not in the AOT: {', '.join(sorted(missing))}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
