#!/usr/bin/env python3
"""Fail if any launcher locale is missing keys or still copies English UI text."""
from __future__ import annotations

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "launcher" / "locales"
REQUIRED = [
    "en", "pt-BR", "pt-PT", "es", "fr", "de", "it", "ja", "ko",
    "zh-CN", "zh-TW", "ru", "nl", "pl", "tr", "uk",
]


def main() -> int:
    en = json.loads((ROOT / "en.json").read_text(encoding="utf-8"))
    errors = []
    for lang in REQUIRED:
        path = ROOT / f"{lang}.json"
        if not path.is_file():
            errors.append(f"missing file {path.name}")
            continue
        table = json.loads(path.read_text(encoding="utf-8"))
        missing = sorted(set(en) - set(table))
        extra = sorted(set(table) - set(en))
        empty = sorted(k for k, v in table.items() if not str(v).strip())
        if missing:
            errors.append(f"{lang}: missing {missing}")
        if extra:
            errors.append(f"{lang}: extra {extra}")
        if empty:
            errors.append(f"{lang}: empty {empty}")
        if lang != "en":
            copied = [k for k, v in table.items() if v == en.get(k) and k not in {"about.title", "common.ok"}]
            # Brand names and a few identical technical labels may match English.
            copied = [k for k in copied if not k.startswith("about.title")]
            if len(copied) > 8:
                errors.append(f"{lang}: too many untranslated keys {copied[:12]}")
    if errors:
        print("\n".join(errors))
        return 1
    print(f"ok: {len(REQUIRED)} languages, {len(en)} keys")
    return 0


if __name__ == "__main__":
    sys.exit(main())
