# Switch probe

A small homebrew application for the Nintendo Switch port study
([audit](../../../docs/NINTENDO_SWITCH_HOMEbrew_PORT_AUDIT.md)). It contains no game
code or data and is not part of any existing build.

It reports the console model, firmware, Atmosphère version, memory and CPU speed, then
tests what the runtime depends on: a 4 GiB guest window aligned to 4 GiB, 28 threads with
1 MiB stacks, thread-locals, C++ exceptions, files, controllers, vibration, audio and a
clean exit.

It writes only to `sdmc:/switch/sonic4-probe/`. It does not read the serial number, keys or
accounts, and it changes no setting or clock.

## Build

```bash
DEVKITPRO=/opt/devkitpro ./build.sh     # build/switch-probe/sonic4-probe.nro
```

## Run

1. Copy `sonic4-probe.nro` to `sdmc:/switch/sonic4-probe/`.
2. Open the Homebrew Menu by holding **R** while starting an installed game. From the
   album it runs with limited memory and the guest memory test fails.
3. Start "Sonic 4 Switch Probe". A plays a tone, B vibrates, the left stick moves the
   square, + exits.
4. The results are in `sdmc:/switch/sonic4-probe/report.txt`.

Over Wi-Fi, press Y in the Homebrew Menu and run
`nxlink -s -p sonic4-probe/sonic4-probe.nro sonic4-probe.nro` on the PC: it sends the file,
starts it and prints the log. Without `-p` the file goes to `sdmc:/switch/`, outside the
probe's folder.
