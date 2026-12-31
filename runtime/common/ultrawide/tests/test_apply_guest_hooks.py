#!/usr/bin/env python3
"""Checks the tool that routes lifted functions through the hooks."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import apply_guest_hooks as tool  # noqa: E402

HOOKS = tool.hooked_functions("".join(p.read_text(encoding="utf-8") for p in tool.HOOKS_SOURCES))


def lifted(name: str) -> str:
    return f"void func_{name}(ppu_context* ctx) {{\n    ctx->gpr[3] = 1;\n}}\n"


class ApplyGuestHooks(unittest.TestCase):
    def run_tool(self, aot: Path, out: Path) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(HERE.parent / "apply_guest_hooks.py"),
                               "--aot", str(aot), "--out", str(out)],
                              capture_output=True, text=True, check=False)

    def test_hooks_are_listed_once(self):
        self.assertTrue(HOOKS)
        self.assertEqual(len(HOOKS), len(set(HOOKS)))

    def test_definition_is_wrapped_and_calls_are_kept(self):
        text = lifted("00000010") + "void func_00000020(ppu_context* ctx) {\n    func_00000010(ctx);\n}\n"
        out, done = tool.rewrite(text, ["00000010"])
        self.assertEqual(done, ["00000010"])
        self.assertIn("sonic4_uw_00000010(ctx, func_00000010_original);", out)
        self.assertIn("    func_00000010(ctx);\n", out)      # callers now reach the hook
        self.assertEqual(out.count("ctx->gpr[3] = 1;"), 1)

    def test_functions_for_scripts(self):
        text, done = tool.rewrite(lifted("00000010") + lifted("00000020"), ["00000010"], ["00000020", "00000010"])
        self.assertEqual(done, ["00000010", "00000020"])
        self.assertIn("sonic4_script_run(1, ctx, func_00000010_hooked); else func_00000010_hooked(ctx);", text)
        self.assertIn("sonic4_script_run(0, ctx, func_00000020_original); else func_00000020_original(ctx);", text)
        listed = tool.script_functions("# text\n00000010 one   # r3\n00000020 two\n")
        self.assertEqual(listed, [("00000010", "one"), ("00000020", "two")])
        self.assertIn('{ 0x00000010u, "one" }', tool.script_table(listed))

    def test_aot_is_untouched_and_only_hooked_files_are_copied(self):
        with tempfile.TemporaryDirectory() as tmp:
            aot, out = Path(tmp, "aot"), Path(tmp, "out")
            aot.mkdir()
            (aot / "a.cpp").write_text("".join(map(lifted, HOOKS)))
            (aot / "b.cpp").write_text(lifted("FFFFFFF0"))
            before = {p.name: p.read_bytes() for p in aot.iterdir()}
            result = self.run_tool(aot, out)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.split(), [(out / "a.cpp").as_posix(), (aot / "b.cpp").as_posix()])
            self.assertEqual(before, {p.name: p.read_bytes() for p in aot.iterdir()})
            stamp = (out / "a.cpp").stat().st_mtime_ns
            self.run_tool(aot, out)                           # no needless rebuild
            self.assertEqual(stamp, (out / "a.cpp").stat().st_mtime_ns)

    def test_missing_function_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            aot = Path(tmp, "aot")
            aot.mkdir()
            (aot / "a.cpp").write_text("".join(map(lifted, HOOKS[1:])))
            result = self.run_tool(aot, Path(tmp, "out"))
            self.assertEqual(result.returncode, 1)
            self.assertIn(HOOKS[0], result.stderr)


if __name__ == "__main__":
    unittest.main()
