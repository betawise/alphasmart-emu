# AS3000 flash (Micron MT28F008B3) checks

Integration checks for the AlphaSmart 3000 flash in MAME's `asma3k` driver:
the `MICRON_MT28F008B3B` intelfsh device (betawise/mame#2) attached on CSA
(betawise/mame#3). The fitted part is a Micron MT28F008B3VG-10 B, bottom boot
(photo in betawise/mame#1).

| Case | What it exercises |
|---|---|
| `flash-device` | Parks the firmware in a RAM loop with interrupts redirected, then drives the flash command interface through the CPU address space: read identifier (89h/99h, repeated because only A0 is decoded), return to read-array mode, erase of each map C block type (16 KiB boot, both 8 KiB parameter, 96 KiB and 128 KiB main, last block) with neighbours kept, status register 80h, program, NOR programming that only clears bits. |
| `persist-slot` | Mounts a SmartApplet in the driver's image slot; the firmware boots, the applet header is in flash and the applet launches from the Applets menu. |
| `persist-restart` | Restarts with the flash NVRAM from `persist-slot` only (fresh SRAM, no slot image); the applet is still in flash and launches. |

Every case uses fresh, disposable NVRAM and configuration in the output
directory. Firmware-free expectations come from the Micron MT28F008B3 datasheet
(device identification and bottom-boot memory map, map C).

## Running

```sh
python3 devices/flash-as3k/flashtest.py --mame /path/to/mame \
  --rompath /path/to/private/roms --applet /path/to/HelloWorld.OS3KApp \
  --output /tmp/as3k-flash-001
```

`--rompath` must contain `asma3k/os3krom.os3kos`, `asma3k/smallos3krom.os3kos`
and the KS0066 character ROM. The applet is Betawise's HelloWorld
(`applets/HelloWorld`); `--applet-id` and `--text` change the expected applet
ID (default `A1A0`) and LCD text (default `hello, world`). The runner prints
ROM and applet SHA-256 values, each `CHECK` line and a final pass count.

## Validation (2026-12-03)

- MAME: betawise/mame `alphasmart` 6a7b11d with #2 and #3 as of 2026-12-03,
  without #4 (EZ328 chip-select mask). Reduced build, aarch64.
- ROMs: `os3krom.os3kos`
  `732dca63399d883071ce41cc07ad352fa19c506b7b8c307ace16d5c53e6f8708`,
  `smallos3krom.os3kos`
  `479adbe2f873da053046a749f95d2c86eeada23df442237a613b09e9780fd874`.
- Applet: HelloWorld from betawise/betawise, built with m68k-elf-gcc 16.1.
- Result: `flash-device` 14/14 checks, `persist-slot` and `persist-restart`
  pass; 3/3. Erase busy time was 13 frames for 16/8 KiB blocks and 50 frames
  for 96/128 KiB blocks (the device's approximate 250 ms / 1 s).

## Limits

- `flash-device` replaces the firmware's vectors and erases blocks, so the
  disposable flash is not bootable afterwards. It does not model or test
  RP#/WP# boot block protection, suspend/resume, or real erase timing.
- The SmartApplet slot writes the image directly into flash, as for a
  pre-programmed part; it does not exercise the firmware's own programming path.
  Installation through Manager/neotools over the PDIUSBD11 is a separate case,
  not included here.
- Results on other AS3000 ROM revisions or physical hardware are not implied.
