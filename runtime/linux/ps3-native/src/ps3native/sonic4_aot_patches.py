#!/usr/bin/env python3
"""Reproducible post-lift AOT fixes for Sonic 4 Episode I (NPEB00153).

Incorporates the CRI BGM enter-loading race fix in `func_001AF64C`
(`ppu_recomp_boot_a0006.cpp`) directly into the AOT generation & build
pipeline so regenerating `boot/` from `EU_Retail.ELF` reproduces the exact
working code without manual edits.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import sys

SIGNATURE = "void func_001AF64C(ppu_context* ctx)"

UNPATCHED_AF64C_BLOCK = """\
loc_001AF664:
        ctx->gpr[0] = vm_read32(ctx->gpr[3] + 0x7A0);
        { int64_t a = (int32_t)ctx->gpr[0]; int64_t b = (int64_t)0; uint32_t cr_val = ((a < b) ? 8 : (a > b) ? 4 : 2) | ((ctx->xer >> 31) & 1u); ctx->cr = (ctx->cr & ~(0xFu << 0)) | (cr_val << 0); }
        if ((!((ctx->cr >> 2) & 1))) goto loc_001AF67C;
        ctx->gpr[0] = (int64_t)(int32_t)(1);
        vm_write32(ctx->gpr[3] + 0x778, ctx->gpr[0]);
        return;
loc_001AF67C:"""

PATCHED_AF64C_BLOCK = """\
loc_001AF664:
        ctx->gpr[0] = vm_read32(ctx->gpr[3] + 0x7A0);
        { int64_t a = (int32_t)ctx->gpr[0]; int64_t b = (int64_t)0; uint32_t cr_val = ((a < b) ? 8 : (a > b) ? 4 : 2) | ((ctx->xer >> 31) & 1u); ctx->cr = (ctx->cr & ~(0xFu << 0)) | (cr_val << 0); }
        if ((!((ctx->cr >> 2) & 1))) goto loc_001AF67C;
        ctx->gpr[0] = (int64_t)(int32_t)(1);
        vm_write32(ctx->gpr[3] + 0x778, ctx->gpr[0]);
        /* BGM fix: entering loading must clear +0x790. A premature BA030 during
           voice1-attach can set 790=1 before 001B9534 links the stream node; with
           790 stuck, AFAB4/AFF88 skip further leave-loading scans and 001B64A4
           never runs (title stays code=1 / voice1 0x80000001). */
        { ctx->gpr[0] = (int64_t)(int32_t)(0);
          vm_write32(ctx->gpr[3] + 0x790, ctx->gpr[0]);
          ctx->gpr[0] = (int64_t)(int32_t)(1);
        }
        return;
loc_001AF67C:"""


def apply_sonic4_boot_patches(boot_dir: Path, verify_only: bool = False, region_map: str | None = None) -> bool:
    """Apply or verify Sonic 4 post-lift patches in `boot_dir`.

    Returns True when `func_001AF64C` is verified patched (either newly
    applied or already present). Raises ValueError if `func_001AF64C` is
    absent or does not match either expected form. `region_map` is the file of
    runtime/regions for an edition other than the EU one.
    """
    boot_dir = Path(boot_dir)
    signature, unpatched, patched = SIGNATURE, UNPATCHED_AF64C_BLOCK, PATCHED_AF64C_BLOCK
    if region_map:
        sys.path.insert(0, str(Path(__file__).resolve().parents[5] / "tools" / "regions"))
        from region_sources import RegionMap, translate
        m = RegionMap(Path(region_map))
        moved = [translate(text, m) for text in (signature, unpatched, patched)]
        if any(missing for _, missing in moved):
            raise ValueError(f"func_001AF64C has no pair in {m.region}")
        signature, unpatched, patched = (text for text, _ in moved)
    candidates = sorted(boot_dir.glob("ppu_recomp*.cpp")) + sorted(boot_dir.glob("ppu_recomp*.c"))
    for path in candidates:
        text = path.read_text(encoding="utf-8")
        if signature not in text:
            continue
        if patched in text:
            return True
        if unpatched not in text:
            raise ValueError(f"{path}: func_001AF64C body differs from expected lifted form")
        if verify_only:
            raise ValueError(f"{path}: func_001AF64C BGM race fix is NOT applied")
        updated = text.replace(unpatched, patched, 1)
        path.write_text(updated, encoding="utf-8", newline="\n")
        return True
    raise ValueError(f"{boot_dir}: func_001AF64C not found in any ppu_recomp source")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--apply", metavar="BOOT_DIR", help="idempotently apply Sonic 4 AOT patches")
    group.add_argument("--verify", metavar="BOOT_DIR", help="verify Sonic 4 AOT patches are present")
    parser.add_argument("--region-map", help="runtime/regions/<title id>.json, for an edition other than the EU one")
    args = parser.parse_args()
    target = Path(args.apply or args.verify)
    apply_sonic4_boot_patches(target, verify_only=bool(args.verify), region_map=args.region_map)
    mode = "verified" if args.verify else "applied/verified"
    print(f"[sonic4_aot_patches] func_001AF64C BGM fix {mode} in {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
