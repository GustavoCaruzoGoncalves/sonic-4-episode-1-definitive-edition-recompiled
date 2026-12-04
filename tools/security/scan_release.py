#!/usr/bin/env python3
"""Scan a tree, a git checkout or release archives for content that must never ship.

Checks:
  * forbidden file types (.pkg, .rap, .cpk, .edat, PS3 ELF/SELF, keys files, ...)
  * PS3 container magics regardless of extension (PKG, SCE/SELF, NPD, CPK, PSF,
    big-endian PPC64 ELF)
  * known platform keys, detected by the SHA-256 of every 16-byte window, so the
    list in known_key_hashes.txt identifies keys without containing them.
    Text files are searched for hex spellings (0xAB,... / "ab12..." / \\xab);
    binaries are searched raw with --deep.
  * optionally the raw bytes of local secret files (--secret-file: your keys
    file, your .rap) -- only for local release checks, never in CI.

Exit status 1 when anything is found.

  python tools/security/scan_release.py --git .
  python tools/security/scan_release.py --deep --archive dist/*.zip dist/*.apk
  python tools/security/scan_release.py hash-keys --keys-file my.keys --source f.c
"""

from __future__ import annotations

import argparse
import fnmatch
import hashlib
import io
import os
import re
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
DEFAULT_HASHES = HERE / "known_key_hashes.txt"

FORBIDDEN_EXT = {
    ".pkg", ".rap", ".rif", ".cpk", ".edat", ".sdat", ".elf", ".self", ".sprx",
    ".bin.edat", ".keys", ".rifkey", ".at3", ".sfo", ".rec", ".iso",
}
FORBIDDEN_NAMES = {"eboot.bin", "param.sfo", "keys", "ldr_curves", "vsh_curves", "act.dat", "idps"}
# Synthetic test inputs that are known-good despite the name.
ALLOW_GLOBS = [
    "*/tests/fixtures/*",
    "*/runtime/spu/tests/*",
]

TEXT_EXT = {
    ".c", ".h", ".cpp", ".hpp", ".cc", ".m", ".mm", ".rs", ".py", ".java", ".kt",
    ".kts", ".gradle", ".txt", ".md", ".json", ".toml", ".yml", ".yaml", ".cmake",
    ".ps1", ".sh", ".bat", ".xml", ".ini", ".cfg", ".patch", ".diff", ".s", ".S",
    ".glsl", ".hlsl", ".metal", ".properties", ".pro", ".lock", ".csv", ".html",
}

HEX_0X = re.compile(r"(?:0x[0-9a-fA-F]{2}[\s,]*){16,}")
HEX_ESC = re.compile(r"(?:\\x[0-9a-fA-F]{2}){16,}")
HEX_RUN = re.compile(r"[0-9a-fA-F]{32,}")


def load_hashes(path: Path) -> dict[str, str]:
    out: dict[str, str] = {}
    if not path.exists():
        return out
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        h, _, label = line.partition(" ")
        out[h.lower()] = label.strip()
    return out


def windows16(data: bytes):
    for i in range(0, len(data) - 15):
        yield data[i:i + 16]


def hex_blobs(text: str):
    for m in HEX_0X.finditer(text):
        yield bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", m.group(0)))
    for m in HEX_ESC.finditer(text):
        yield bytes(int(x, 16) for x in re.findall(r"\\x([0-9a-fA-F]{2})", m.group(0)))
    for m in HEX_RUN.finditer(text):
        s = m.group(0)
        for off in (0, 1):
            t = s[off:]
            t = t[: len(t) // 2 * 2]
            if len(t) >= 32:
                yield bytes.fromhex(t)


def magic_of(head: bytes) -> str | None:
    if head.startswith(b"\x7fPKG"):
        return "PS3 PKG"
    if head.startswith(b"SCE\x00"):
        return "SCE/SELF container"
    if head.startswith(b"NPD\x00"):
        return "NPD/EDAT"
    if head.startswith(b"CPK "):
        return "CRI CPK archive"
    if head.startswith(b"\x00PSF"):
        return "PARAM.SFO"
    if head.startswith(b"\x7fELF\x02\x02") and len(head) >= 20 and head[18:20] == b"\x00\x15":
        return "big-endian PPC64 ELF (PS3 executable)"
    return None


class Scanner:
    def __init__(self, hashes: dict[str, str], secrets: list[tuple[str, bytes]], deep: bool):
        self.hashes = hashes
        self.secrets = secrets
        self.deep = deep
        self.findings: list[str] = []

    def report(self, where: str, what: str):
        self.findings.append(f"{where}: {what}")

    def allowed(self, rel: str) -> bool:
        r = "/" + rel.replace("\\", "/")
        return any(fnmatch.fnmatch(r, g) for g in ALLOW_GLOBS)

    def check_name(self, rel: str):
        name = rel.replace("\\", "/").rsplit("/", 1)[-1].lower()
        if self.allowed(rel):
            return
        if name in FORBIDDEN_NAMES:
            self.report(rel, "forbidden file name")
            return
        for ext in FORBIDDEN_EXT:
            if name.endswith(ext):
                self.report(rel, f"forbidden file type {ext}")
                return

    def check_hash_windows(self, rel: str, data: bytes, how: str):
        if not self.hashes:
            return
        for w in windows16(data):
            label = self.hashes.get(hashlib.sha256(w).hexdigest())
            if label:
                self.report(rel, f"known key ({label}) {how}")
                return

    def check_bytes(self, rel: str, data: bytes):
        self.check_name(rel)
        m = magic_of(data[:64])
        if m and not self.allowed(rel):
            self.report(rel, f"content magic: {m}")
        for label, secret in self.secrets:
            if secret and secret in data:
                self.report(rel, f"contains raw bytes of local secret {label}")
        ext = os.path.splitext(rel)[1]
        is_text = ext in TEXT_EXT or (b"\x00" not in data[:8192] and len(data) < 8 << 20)
        if is_text:
            text = data.decode("utf-8", "replace")
            for label, secret in self.secrets:
                for spelling in (secret.hex(), secret.hex().upper()):
                    if len(secret) >= 8 and spelling in text:
                        self.report(rel, f"contains hex of local secret {label}")
            for blob in hex_blobs(text):
                before = len(self.findings)
                self.check_hash_windows(rel, blob, "spelled in hex")
                if len(self.findings) != before:
                    break
        elif self.deep:
            self.check_hash_windows(rel, data, "in raw bytes")
        if zipfile.is_zipfile(io.BytesIO(data)) and ext.lower() in {".zip", ".apk", ".jar", ".aar"}:
            self.scan_zip(rel, data)

    def scan_zip(self, rel: str, data: bytes):
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for info in z.infolist():
                if info.is_dir():
                    continue
                self.check_bytes(f"{rel}!/{info.filename}", z.read(info))

    def scan_path(self, base: Path, rel: str):
        p = base / rel
        try:
            data = p.read_bytes()
        except OSError as e:
            self.report(rel, f"unreadable: {e}")
            return
        self.check_bytes(rel, data)


def git_files(repo: Path) -> list[str]:
    out = subprocess.run(["git", "-C", str(repo), "ls-files", "-z", "--cached", "--others",
                          "--exclude-standard"], check=True, capture_output=True).stdout
    return [f for f in out.decode("utf-8").split("\0") if f]


def walk_files(root: Path) -> list[str]:
    skip = {".git", "target", "build", ".gradle", "node_modules", "__pycache__"}
    res = []
    for dp, dns, fns in os.walk(root):
        dns[:] = [d for d in dns if d not in skip]
        for f in fns:
            res.append(os.path.relpath(os.path.join(dp, f), root))
    return res


def parse_keys_file(path: Path) -> list[tuple[str, bytes]]:
    vals = []
    section = "?"
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if line.startswith("["):
            section = line.strip("[]")
            continue
        k, sep, v = line.partition("=")
        v = v.strip()
        if sep and re.fullmatch(r"[0-9a-fA-F]{32,}", v):
            vals.append((f"{section}.{k.strip()}", bytes.fromhex(v[: len(v) // 2 * 2])))
    return vals


def cmd_hash_keys(a) -> int:
    seen: dict[str, str] = load_hashes(Path(a.out)) if a.append else {}
    # Public test vectors and other values that legitimately stay in source.
    keep: set[bytes] = set()
    for src in a.exclude_source or []:
        text = Path(src).read_text(encoding="utf-8", errors="replace")
        keep.update(blob[:16] for blob in hex_blobs(text) if len(blob) >= 16)
    def add(label: str, value: bytes):
        head = value[:16]
        if len(value) < 16 or head in keep or len(set(head)) < 8:
            return
        if all(head[i + 1] - head[i] == head[1] - head[0] for i in range(15)):
            return
        seen.setdefault(hashlib.sha256(head).hexdigest(), label)
    for kf in a.keys_file or []:
        for label, v in parse_keys_file(Path(kf)):
            add(f"keysfile:{label}", v)
    for src in a.source or []:
        text = Path(src).read_text(encoding="utf-8", errors="replace")
        for i, blob in enumerate(hex_blobs(text)):
            if len(blob) in (16, 20, 21, 32, 40):
                add(f"upstream:{Path(src).name}#{i}", blob)
    lines = ["# SHA-256 of the first 16 bytes of each known key. Identifies keys",
             "# without containing them; generated by scan_release.py hash-keys."]
    lines += [f"{h} {l}" for h, l in sorted(seen.items(), key=lambda kv: kv[1])]
    Path(a.out).write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(seen)} key hashes -> {a.out}")
    return 0


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] == "hash-keys":
        ap = argparse.ArgumentParser(prog="scan_release.py hash-keys")
        ap.add_argument("--keys-file", action="append")
        ap.add_argument("--source", action="append")
        ap.add_argument("--exclude-source", action="append",
                        help="file whose hex values are known non-secret (e.g. the redacted source)")
        ap.add_argument("--out", default=str(DEFAULT_HASHES))
        ap.add_argument("--append", action="store_true")
        return cmd_hash_keys(ap.parse_args(sys.argv[2:]))

    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--git", metavar="REPO", help="scan tracked + untracked (non-ignored) files")
    ap.add_argument("--tree", metavar="DIR", action="append", default=[])
    ap.add_argument("--archive", metavar="FILE", nargs="*", default=[])
    ap.add_argument("--hashes", default=str(DEFAULT_HASHES))
    ap.add_argument("--secret-file", action="append", default=[],
                    help="local file whose raw bytes / key values must not appear (keys file, .rap)")
    ap.add_argument("--deep", action="store_true", help="hash-scan binaries too (slow)")
    a = ap.parse_args()

    secrets: list[tuple[str, bytes]] = []
    for sf in a.secret_file:
        p = Path(sf)
        raw = p.read_bytes()
        if len(raw) <= 64:
            secrets.append((p.name, raw))
        else:
            secrets += [(f"{p.name}:{label}", v) for label, v in parse_keys_file(p)]
    # Placeholder values (all zeros, repeated bytes) occur in any binary and are not secrets.
    trivial = [label for label, v in secrets if len(set(v)) < 8]
    secrets = [(label, v) for label, v in secrets if len(set(v)) >= 8]
    if trivial:
        print(f"skipped {len(trivial)} trivial secret value(s): {', '.join(trivial)}")
    sc = Scanner(load_hashes(Path(a.hashes)), secrets, a.deep)

    n = 0
    if a.git:
        repo = Path(a.git)
        for rel in git_files(repo):
            sc.scan_path(repo, rel); n += 1
    for t in a.tree:
        root = Path(t)
        for rel in walk_files(root):
            sc.scan_path(root, rel); n += 1
    for arc in a.archive:
        p = Path(arc)
        sc.check_bytes(p.name, p.read_bytes()); n += 1

    for f in sc.findings:
        print("FOUND", f)
    print(f"scanned {n} top-level files, {len(sc.hashes)} key hashes, "
          f"{len(secrets)} local secrets: {len(sc.findings)} finding(s)")
    return 1 if sc.findings else 0


if __name__ == "__main__":
    sys.exit(main())
