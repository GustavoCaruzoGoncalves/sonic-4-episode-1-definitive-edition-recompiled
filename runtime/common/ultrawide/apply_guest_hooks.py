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


def rewrite(text: str, functions: list[str]) -> tuple[str, list[str]]:
    done = []
    for name in functions:
        signature = f"void func_{name}(ppu_context* ctx) {{"
        count = text.count(signature)
        if count == 0:
            continue
        if count != 1:
            raise ValueError(f"func_{name} is defined {count} times")
        wrapper = (
            f'extern "C" void sonic4_uw_{name}(ppu_context* ctx, void (*original)(ppu_context*));\n'
            f"static void func_{name}_original(ppu_context* ctx);\n"
            f"void func_{name}(ppu_context* ctx) {{ sonic4_uw_{name}(ctx, func_{name}_original); }}\n"
            f"static void func_{name}_original(ppu_context* ctx) {{"
        )
        text = text.replace(signature, wrapper)
        done.append(name)
    return text, done


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--aot", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--hooks", type=Path, action="append", default=[],
                        help="another file with SONIC4_UW_HOOK lines, for features only some platforms have")
    args = parser.parse_args()

    functions = hooked_functions("".join(p.read_text(encoding="utf-8") for p in (*HOOKS_SOURCES, *args.hooks)))
    twice = sorted({f for f in functions if functions.count(f) > 1})
    if twice:
        print(f"guest hooks: hooked by more than one file: {', '.join(twice)}", file=sys.stderr)
        return 1
    missing = set(functions)
    args.out.mkdir(parents=True, exist_ok=True)
    sources = sorted([*args.aot.glob("*.cpp"), *args.aot.glob("*.c")])
    for path in sources:
        text = path.read_text(encoding="utf-8")
        text, done = rewrite(text, functions)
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
