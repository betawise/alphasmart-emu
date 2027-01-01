# Original Neo coverage and parity limits

The initial audit used emulator revision `03e1cfb` and MAME baseline
`f66d2c0a54595f80c76873e74022635009a7e64e`. The implementation now exposes
all three models. The results below are targeted emulator qualification,
not complete MAME parity or physical hardware testing.

## Hardware and firmware differences

The existing implementations share the CPU, 512 KiB SRAM, keyboard matrix,
dual-controller LCD and DragonBall timing machinery between the two Neos.
The important modeled differences are:

| Property | Neo | Neo2 |
| --- | --- | --- |
| NOR capacity | 2 MiB | 4 MiB |
| NOR identification | `0020:2249` | `0020:2257` |
| Bottom 64 KiB sectors | 16/8/8/32 KiB | Eight 8 KiB sectors |
| Computer USB controller | ISP1161 device port | ISP1763 device port |
| Factory SmallROM used by current fixtures | 2005 | 2012 |

These are emulator profiles; the MAME driver qualifies some physical chip
identifications and cable signals as provisional. Flash programming/status
timing also needs comparison rather than an assumption of identical behavior.
Wireless is outside this audit and is not an implemented emulator feature.

The SmallROM matters independently of flash capacity. System 3.15 chooses
its USB driver using the revision at flash offsets `0x414..0x415`.
Changing firmware must not silently change the emulated USB chip.
On boards at or below 2 MiB, a zero revision tens byte at `0x414` makes
System 3.15 end the native applet range at absolute `0x5f0000`, reserving the
last 64 KiB. A nonzero byte gives `0x600000` on a 2 MiB board. At 4 MiB the
native ceiling is `0x800000`, independently of SmallROM revision.
Offline injection also preserves the updater's compatibility segment at
`0x5ffc00`; a higher native ceiling does not make that segment free space.

## Existing support and gaps

| Area | Current state |
| --- | --- |
| Board core | Explicit hardware profiles choose flash capacity and USB controller. Changing SmallROM does not change the chip. GPIO exposes cable state and the legacy interrupt. |
| NOR | Implements 2 MiB ID/CFI and bottom-boot erase geometry. Unit coverage includes a 16 KiB boot-sector boundary. |
| ISP1161 | Single-buffer device transfers exist. Unit tests cover chip ID, interrupt acknowledgement, FIFO ownership and odd-byte packing. |
| Instrumentation | Lua accepts public model IDs, with its old bool/argument-nine form retained. Python's `Board(image, model)` accepts either Neo; old `Neo(image)` callers retain geometry inference. |
| Model API | Public IDs are `Neo`, `Neo2`, `3000`. Existing WASM numeric values remain 0=Neo2 and 1=3000; 2 selects Neo. |
| Firmware assembly | Allocates the selected hardware capacity. Either Neo can load either supported SmallROM. |
| Ordinary emulator | Both Neos support boot, HID typing, sessions and transactional Manager installation. Session size checks reject cross-model flash. Existing Neo2/3000 ASM1 identity calculation is unchanged. |
| Initial applet placement | Uses capacity and the loaded SmallROM revision, bounded by the compatibility segment. Boundary tests cover both revisions on both capacities. |
| Desktop | Offers all three hardware profiles and `--model ID --firmware DIR`; old `--neo` retains its Neo2 meaning. |
| Browser | Offers three independent storage profiles and canonical bundle IDs. Either known Neo SmallROM is accepted for either Neo. Old Neo browser storage belongs to Neo2. |
| Firmware revisions | HID lookup offsets are fixed to Neo System 3.15. Prepared-image tests using raw matrix contacts do not establish HID support on earlier systems. |

The desktop firmware loader and Node WASM check also accept MAME's original
`smallos3kneorom-2005.os3kos` filename as a fallback.

USB coverage is not equivalent to MAME's ISP1161 implementation:
[LegacyUsb](native/board/legacy-usb.h) does not model explicit DATA toggles,
suspend/resume, or retry behavior to the extent covered by the historical
[ISP1161 tests](tests/usb/isp1161.md). Host, isochronous and double-buffer
operation are not qualified. The built-in Manager's enumeration, HID mode
switch, upload, cancellation and duplicate handling now pass on original Neo.
This does not close the lower-level USB protocol differences.

Some historical controller test scripts still use `asneo1`/`asneo`; current
MAME uses `asmaneo`/`asmaneo2`. Those scripts need compatibility updates before
they can serve as a current differential gate.

## Checks run

The three-model implementation is exercised by
[`native/check-models.py`](native/check-models.py):

- Original Neo with 2005 SmallROM/System 3.15, Neo2 with 2012 SmallROM/System
  3.15, and 3000 with System 3.01 pass native acceptance: boot, exact glyphs,
  typing, save/reopen, Calculator installation and execution. Neo's reserved
  flash tail remains byte-for-byte unchanged. Cancellation and repeated
  installation preserve the live session.
- All three pass the Node/WASM boot, typing, saved-session, malformed-RAM,
  geometry and invalid-model checks.
- All three pass neotools document read/write and exact readback after cold
  reopen, plus real firmware Manager Calculator installation over the local
  emulated USB bridge.
- Neo with newer SmallROM and Neo2 with original SmallROM pass offline boot,
  glyph, native ceiling and saved-document checks. USB on these mixed pairs
  is not qualified: the selected firmware driver may not match the hardware.
- Chromium passes three-model first boot with the default bundles, Hello
  World exact glyphs, complete canvas/board pixel equality, and save/reopen.
  Neo2 and 3000 also pass old-key firmware/session migration; hashing verifies
  unchanged legacy backups, and Neo's separate session remains unchanged.
- Firmware-free frontend tests cover every historical storage alias,
  canonical precedence, read-only fallback, reset and model isolation.

See [native validation](native/README.md#validation) and
[browser procedures](WEB-VALIDATION.md) for commands and limitations.

The initial audit also established:

- All eight existing native CTests passed, including the 2 MiB NOR and
  legacy USB component assertions described above.
- BetaWise's `tests/filemanager/installer/check-neo-boot.py` passed all six
  cases with the Moira runner: Neo2, factory Neo, updated SmallROM on Neo,
  alternate handoff, primary-name fallback and absent secondary identity.
  The test checks the observed handoff, native applet ceiling, USB chip ID
  and unchanged flash. It uses disposable fixtures and no physical USB.

The six observed handoff/ceiling pairs were, in that order:
`40143e/800000`, `401328/5f0000`, `40143e/600000`, `401486/600000`,
`401486/600000`, `40143e/600000`.

No full BetaWise integration gate, complete earlier-system matrix or
physical-device test has been run for this change. No new MAME build or
three-model differential browser comparison is claimed.

## Remaining parity work

1. Close ISP1161 device-mode differences with deterministic component and
   MAME differential tests, including retries, toggles and cable transitions.
2. Extend firmware revision coverage beyond the pinned systems, including
   HID tables, boot transitions and failure reporting for mismatched USB drivers.
3. Extend full-flash Manager and MAME differential acceptance. The current
   boundary test checks offline placement, not a firmware upload to every
   last-byte boundary.
4. Run the full relevant BetaWise ROM gate before claiming parity.

MAME names belong at compatibility boundaries, not in the new model API.
In particular, existing browser `asneo` records describe Neo2, not Neo.
Map legacy `asneo`/`asmaneo2` to `Neo2`, `asmaneo`/`asneo1` to `Neo`, and
`asma3k` to `3000` where those historical formats are actually supported.
Preserve their original storage as read-only migration backups.
The desktop's existing `--neo` flag also historically selects Neo2; do not
silently reinterpret it. An explicit `--model Neo|Neo2|3000` interface avoids
that ambiguity while old flags can retain documented compatibility behavior.
