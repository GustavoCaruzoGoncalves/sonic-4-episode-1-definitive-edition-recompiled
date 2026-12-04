# Contributing

Thanks for helping. This is an Alpha; bug reports with logs are the most useful
contribution right now.

## Hard rules

- **Never commit or attach game files or keys**: `.pkg`, `.rap`, `.rif`, `.cpk`,
  `.elf`, `.self`, `.sprx`, `.edat`, `.sdat`, `PARAM.SFO`, `EBOOT.BIN`, extracted game
  data, textures, audio, decrypted executables, generated AOT sources (they are
  derived from the game), keys files, licences or personal dumps. This includes
  issues, pull requests, screenshots of hex dumps and log excerpts.
- Do not copy code from GPL projects (for example RPCS3) into this repository. Using
  them as a behavioural reference is fine; say so in the pull request.
- Keep upstream licence headers and `LICENSE` files in vendored code.
- Run the scanner before pushing:

  ```powershell
  python tools/security/scan_release.py --git .
  ```

## Reporting a bug

Include: platform (Windows version and GPU, or Android device and Android version),
the release version, what you did, what happened, and the logs:

- Windows: launcher "Logs & Diagnóstico" → export the diagnostic ZIP (it never
  contains `.rap` files or keys).
- Android: home screen → "View log" → "Copy".

## Code

- Match the style of the file you edit. Rust: `cargo fmt` and `cargo clippy` clean
  for new code. C/C++: follow the surrounding file.
- Runtime changes go into both `runtime/windows/ps3-native` and
  `runtime/android/ps3-native` when they apply to both; note it in the pull request
  if they do not.
- If you regenerate the AOT inputs or change the toolchain, update
  `runtime/windows/sonic4/expected_hashes.json` in the same pull request and explain why.
- Test what you change on real hardware and list exactly what you tested. Do not
  mark a device or feature as working unless you ran it.

## Pull requests

Small, focused pull requests are easier to review. Describe the change, the
testing, and any third-party code or reference involved.
