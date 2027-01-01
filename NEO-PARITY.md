# Original Neo coverage audit

Audited against emulator revision `03e1cfb` and the recorded MAME baseline
`f66d2c0a54595f80c76873e74022635009a7e64e`. This is an implementation and
targeted-test audit, not full model qualification or physical hardware testing.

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
On a 2 MiB board with the original SmallROM, the native applet range ends at
absolute address `0x5f0000`, reserving the last 64 KiB. A newer SmallROM can
instead report `0x600000` and use a different boot handoff. This is not just
a capacity parameter change.

## Existing support and gaps

| Area | Current state |
| --- | --- |
| Board core | Accepts prepared 2 MiB flash and selects ISP1161 from its size. GPIO exposes cable state and the legacy interrupt. |
| NOR | Implements 2 MiB ID/CFI and bottom-boot erase geometry. Unit coverage includes a 16 KiB boot-sector boundary. |
| ISP1161 | Single-buffer device transfers exist. Unit tests cover chip ID, interrupt acknowledgement, FIFO ownership and odd-byte packing. |
| Instrumentation | Lua and Python accept prepared 2 MiB images. BetaWise's compatibility adapter recognizes MAME's original-Neo ID. |
| Model API | Only `Model::Neo` and `Model::AS3000` exist; the ordinary `Neo` path currently means Neo2 hardware. |
| Firmware assembly | `Assemble` always allocates 4 MiB for a Neo. It has no explicit original-Neo profile. |
| Ordinary emulator | `Emulator::State` rejects 2 MiB Neo media. Thus desktop, Manager installation and browser cannot use the existing original-Neo board path. |
| Initial applet placement | `AppletPosition` always uses offset `0x1ffc00` as the Neo ceiling; the original SmallROM requires `0x1f0000`. |
| Desktop | Offers only Neo and 3000, with no original-Neo selection. |
| Browser | Offers only the current Neo2 and AS3000 profiles. Firmware hashes, flash validation, WASM startup and session geometry need a third profile. |
| Firmware revisions | HID lookup offsets are fixed to Neo System 3.15. Prepared-image tests using raw matrix contacts do not establish HID support on earlier systems. |

The Lua path works with prepared flash, but its no-NVRAM path still uses the
4 MiB assembler and then checks for 2 MiB. Its generic SmallROM filename also
differs from MAME's original-Neo `smallos3kneorom-2005.os3kos`.

USB coverage is not equivalent to MAME's ISP1161 implementation:
[LegacyUsb](native/board/legacy-usb.h) does not model explicit DATA toggles,
suspend/resume, or retry behavior to the extent covered by the historical
[ISP1161 tests](tests/usb/isp1161.md). Host, isochronous and double-buffer
operation are not qualified. The built-in Manager's enumeration, HID mode
switch, upload, cancellation and duplicate handling must be tested on the
original controller, not inferred from Neo2 results.

Some historical controller test scripts still use `asneo1`/`asneo`; current
MAME uses `asmaneo`/`asmaneo2`. Those scripts need compatibility updates before
they can serve as a current differential gate.

## Checks run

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

These checks do not establish original-Neo editor/session, firmware Manager,
browser or complete USB parity. No MAME build, full BetaWise integration gate,
earlier-system matrix or physical-device test was run for this audit.
Task-owned temporary fixtures were removed.

## Proposed implementation order

1. Introduce explicit profiles with public IDs `Neo`, `Neo2`, and `3000`.
   Keep shared Neo-family code; select hardware from the profile, not writable
   firmware bytes or incidental image length.
2. Make firmware assembly, flash geometry, applet bounds and saved-session
   validation profile-aware. Qualify the factory SmallROM/System 3.15 pair
   first. Keep unsupported or mismatched firmware behavior explicit.
3. Add original-Neo native acceptance for boot, physical and HID input, exact
   screen output, save/reopen and Manager installation, including cancellation,
   duplicates, full-flash boundaries and preservation of the reserved tail.
4. Close ISP1161 device-mode differences with deterministic component and
   MAME differential tests, including retries, toggles and cable transitions.
5. Expose all three profiles in desktop and browser. Test original-Neo
   startup bundles, saved-session installs and independent storage on each.
   Run the full relevant BetaWise ROM gate before claiming parity.

MAME names belong at compatibility boundaries, not in the new model API.
In particular, existing browser `asneo` records describe Neo2, not Neo.
Map legacy `asneo`/`asmaneo2` to `Neo2`, `asmaneo`/`asneo1` to `Neo`, and
`asma3k` to `3000` where those historical formats are actually supported.
Preserve their original storage as read-only migration backups.
The desktop's existing `--neo` flag also historically selects Neo2; do not
silently reinterpret it. An explicit `--model Neo|Neo2|3000` interface avoids
that ambiguity while old flags can retain documented compatibility behavior.
