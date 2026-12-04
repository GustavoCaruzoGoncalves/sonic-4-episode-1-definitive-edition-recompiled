"""Lists the third-party Rust crates linked into a Cargo package, grouped by licence.

    python tools/licenses/rust_licenses.py launcher/Cargo.toml [--target x86_64-pc-windows-msvc]
"""
import argparse
import json
import subprocess
from collections import defaultdict


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("manifest")
    ap.add_argument("--target")
    a = ap.parse_args()
    cmd = ["cargo", "metadata", "--format-version", "1", "--locked", "--manifest-path", a.manifest]
    if a.target:
        cmd += ["--filter-platform", a.target]
    meta = json.loads(subprocess.check_output(cmd))
    workspace = set(meta["workspace_members"])
    pkgs = {p["id"]: p for p in meta["packages"]}
    # Normal (non-build, non-dev) dependency closure of the workspace members.
    nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
    seen, stack = set(), list(workspace)
    while stack:
        nid = stack.pop()
        if nid in seen:
            continue
        seen.add(nid)
        for dep in nodes[nid]["deps"]:
            if any(k["kind"] is None for k in dep["dep_kinds"]):
                stack.append(dep["pkg"])
    by_license = defaultdict(list)
    for nid in sorted(seen - workspace, key=lambda i: pkgs[i]["name"]):
        p = pkgs[nid]
        if p.get("source") is None:
            continue
        by_license[p.get("license") or "UNKNOWN"].append(f'{p["name"]} {p["version"]}')
    for lic in sorted(by_license):
        print(f"- **{lic}**: " + ", ".join(by_license[lic]))


if __name__ == "__main__":
    main()
