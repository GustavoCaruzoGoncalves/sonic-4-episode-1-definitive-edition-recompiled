# Keys file

Sonic 4 Recomp contains **no PlayStation 3 keys**: not in the source, not in the
Windows package and not in the APK. To import your game you supply your own keys
file. This page documents the format only; it does not tell you where to get keys.

The file is used:

- by the import step (Windows launcher, Android app, `sonic4-prep` CLI) to read the
  PKG, convert the `.rap` licence and decrypt `EBOOT.BIN`;
- by the runtime, through `PS3RECOMP_KEYS_FILE`, only if a game opens EDAT/SDAT
  files (Sonic 4 does not in the tested paths).

Windows remembers the path you picked. Android copies the file into the app's
private storage (`files/user.keys`) so you can re-import later; "Clear all data"
deletes it. Key values are never written to logs or diagnostic exports.

## Format

An INI-style text file, at most 1 MiB, compatible with the `keys` file used by
scetool. Lines starting with `#` or `;` are comments. Section names are matched
case-insensitively; hex values may contain spaces.

```ini
[SECTION_NAME]
key=<hex>
```

SELF loader sections use the scetool fields. The section name does not matter;
the import picks the section whose `self_type` and `revision` match the EBOOT:

```ini
[appldr]
type=SELF
revision=<hex>
self_type=NPDRM
erk=<hex>
riv=<hex>
pub=<hex>
priv=<hex>
ctype=<number>
```

## Required sections

| Section | Used for | Size |
|---|---|---|
| `PKG_AES_KEY` | PKG header and data decryption | 16 bytes |
| `RAP_KEY`, `RAP_PBOX`, `RAP_E1`, `RAP_E2` | `.rap` to klicensee conversion | 16 bytes each |
| `NP_klic_key` | NPDRM klicensee decryption | 16 bytes |
| a section with `self_type=NPDRM` and the EBOOT's key revision | `EBOOT.BIN` (NPDRM SELF) decryption | `erk` 32 bytes, `riv` 16 bytes |

`PKG_AES_KEY` and the four `RAP_*` sections are not part of a stock scetool keys
file (scetool keeps those values built in); add them as plain `[NAME]` + `key=`
sections.

The import reports exactly which sections are missing, by name, without printing
any value.

## Optional sections (runtime, other tools)

| Section | Used by |
|---|---|
| `EDAT_KEY_0`, `EDAT_KEY_1`, `NP_OMAC_KEY_2`, `SDAT_KEY` | runtime EDAT/SDAT reader (`libs/filesystem/edat.c`) |
| `NP_PSX_KEY`, `NP_klic_free`, `NP_PSP_KEY_1`, `NP_PSP_KEY_2` | EDAT klicensee candidates |
| `PSP_PKG_KEY` | `tools/pkg_extract.py` for PSP-type packages |

## Safety

- Never commit a keys file. `.gitignore` excludes `*.keys`, and
  `tools/security/scan_release.py` fails on keys files and on known key values.
- Do not attach your keys file to bug reports. The launcher's diagnostic export
  and the Android log viewer do not include it.
