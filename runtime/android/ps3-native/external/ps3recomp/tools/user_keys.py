"""Platform keys read from the user's own keys file -- none ship with the tools.

The file is the scetool-style INI named by $PS3RECOMP_KEYS_FILE:

    [PKG_AES_KEY]
    key=<32 hex chars>
"""
import functools
import os
import re


@functools.lru_cache(maxsize=None)
def user_key(section: str, size: int = 16) -> bytes:
    path = os.environ.get("PS3RECOMP_KEYS_FILE")
    if not path:
        raise SystemExit(f"[{section}] needed: set PS3RECOMP_KEYS_FILE to your keys file")
    current = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if line.startswith("["):
                current = line.strip("[]").strip()
            elif current == section and line.lower().startswith("key="):
                value = line[4:].strip()
                if re.fullmatch(r"[0-9a-fA-F]{%d}" % (size * 2), value):
                    return bytes.fromhex(value)
    raise SystemExit(f"{path}: no valid [{section}] key")
