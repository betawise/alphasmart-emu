# Original Neo coverage and parity limits

The initial audit used emulator source equivalent to
[`2bfc4fc`](https://github.com/betawise/alphasmart-emu/tree/2bfc4fcde37123bb5e9e7fd2c0ae498524080f5f)
and MAME baseline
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
| ISP1161 | Shared MAME/Moira cases cover device transfers, toggles, retry without FIFO consumption, suspend/resume, SOF and disconnect. Both backends also pass the original SmallROM updater exchange. |
| Instrumentation | Lua accepts public model IDs, with its old bool/argument-nine form retained. Python's `Board(image, model)` accepts either Neo; old `Neo(image)` callers retain geometry inference. |
| Model API | Public IDs are `Neo`, `Neo2`, `3000`. Existing WASM numeric values remain 0=Neo2 and 1=3000; 2 selects Neo. |
| Firmware assembly | Allocates the selected hardware capacity. Either Neo can load either supported SmallROM. |
| Ordinary emulator | Both Neos support boot, HID typing, sessions and transactional Manager installation. Session size checks reject cross-model flash. Existing Neo2/3000 ASM1 identity calculation is unchanged. |
| Initial applet placement | Uses capacity and the loaded SmallROM revision, bounded by the compatibility segment. Boundary tests cover both revisions on both capacities. |
| Desktop | Offers all three hardware profiles and `--model ID --firmware DIR`; old `--neo` retains its Neo2 meaning. |
| Browser | Offers three independent storage profiles and canonical bundle IDs. Either known Neo SmallROM is accepted for either Neo. Old Neo browser storage belongs to Neo2. |
| Firmware revisions | Native assembly, applet placement and HID table selection recognize System 3.2, 3.4, 3.7, 3.8 SC, and 3.15. Earlier fixtures pass battery dialogs, AlphaWord typing and saved-document reopen. The four earlier builds also accept a Calculator upload over ISP1161 on Neo; their USB driver is incompatible with Neo2. |

The desktop firmware loader and Node WASM check also accept MAME's original
`smallos3kneorom-2005.os3kos` filename as a fallback.

The [shared ISP1161 cases](tests/usb/isp1161.md) qualify the common
single-buffer, non-isochronous path. MAME also models FIFO allocation and
double buffering, isochronous transfers and additional transaction-error
register behavior that Moira does not yet model.

## Printing and communications

The [NEO/NEO 2 manual](https://manualslib.com/manual/354048/Alphasmart-Neo.html)
documents direct USB printing and infrared beaming. The
[AlphaSmart 3000 guide](https://ib.bsb.br/alphasmart-3000-guide) documents
direct serial/parallel printing with the appropriate cable and infrared
printing on IR-equipped units. Its USB port is for connecting to a computer,
not hosting a printer. The Neo family does not expose a user serial jack;
the serial side of the UART is a board-level connection.

| Path | MAME reference | Moira coverage |
| --- | --- | --- |
| Neo2 direct USB printing | ISP1763 host scheduler and a mounted USB printer byte sink. A matching stock AlphaWord job was not obtained on the reference. | Firmware enumerates the modeled high-speed hub and sends split PTDs to the full-speed printer on port 2. |
| Neo direct USB printing | MAME services the ISP1161 computer port and implements downstream ID/scratch probes. | ISP1161 root port and PIO ATL PTDs drive the shared full-speed printer directly. |
| Neo/Neo2 internal UART and IrDA | Two DragonBall UARTs with mountable wired serial and optical SIR byte-stream peers. | Both UARTs have timed framing, FIFOs, interrupt routing and independent Lua byte-stream peers. [Shared fixtures](tests/serial/check.py) check both loopback paths against MAME and stock Moira IrLAP discovery with an independent peer. Full file beaming and IR printing remain unqualified. |
| 3000 printing and infrared | The PDIUSBD11 computer connection is device-only; the current 3000 driver does not expose a serial/parallel printer sink or IR peer. | Separate hardware workflows beyond the current MAME reference; qualify with independent fixtures. |

Neo2 RF printing is separate from direct USB and IrDA; RF remains out of scope.

With System 3.15 and each model's matching SmallROM, native acceptance
compares complete 50-byte AlphaWord PCL jobs on initial connection,
reconnection, emulator restart and Manager applet installation. Node/WASM
acceptance also compares the complete job through the browser's board API.
Chromium exercises attach, the on-screen Print key and the `.prn` export
on both models, verifying the full download payload.
The printer implements the control and bulk OUT requests needed for this
workflow. The controllers do not model general-purpose USB host behavior,
including isochronous transfers or DMA; real printers and other firmware
revisions have not been tested.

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
- The [archived](HISTORICAL-BACKENDS.md) MAME restart check
  (`native/check-restart.py`) reopened disposable Moira-installed Calculator
  sessions on all three models and verified
  `123-45 = 78` in each guest.
- Shared fixtures pass Neo and Neo2 UART/IrDA loopback, ISP1161 updater
  staging, and 3000 D11 GPIO and reset interrupts on MAME and Moira.
  Neo2 AlphaWord fixtures also match both LCD controllers' full DDRAM
  and flags for two independently specified lines of text.
- Earlier AlphaWord fixtures pass native HID typing and a cold reopen on
  Neo System 3.2, 3.4, 3.7 and 3.8 SC, with 3.7 and 3.8 SC also checked
  on the Neo2 profile.
- Neo with newer SmallROM and Neo2 with original SmallROM pass offline boot,
  glyph, native ceiling and saved-document checks. System 3.15 selects the
  ISP1763 driver at SmallROM revision 14; mismatched pairs report an error
  when attaching a virtual printer or installing through Manager.
- Private-ROM Manager uploads reach the final contiguous writable slot on
  all three factory profiles. Oversized uploads leave the session unchanged,
  the protected flash tail is byte-for-byte intact, and Calculator runs
  after reopening.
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

BetaWise `b4900da` passed the full private-ROM `make -j2 JOBS=2 check-with-rom`
gate with the Moira runner built from source equivalent to
[`8311834`](https://github.com/betawise/alphasmart-emu/tree/8311834678a40b1b7197b360c3c4dd2485e59994).
The run used the pinned BetaWise Moira core and disposable writable scratch
for FlashCards and the other fixtures. The full integration gate (`check-all`),
complete earlier-system matrix, physical-device tests, and a three-model
differential browser run remain outside this result.

## Remaining parity work

1. ISP1161 advanced device behavior remains outside the exercised workflows.
   The 2005 updater on both backends and Manager on System 3.2, 3.4, 3.7,
   3.8 SC and 3.15 used only single-buffer, non-isochronous endpoints at
   up to 64 bytes. Double buffering, isochronous transfers, larger FIFO
   allocations and the extra transaction-error registers remain unqualified.
2. Full stock firmware file beaming and IR printing remain unqualified.
   For a future beaming fixture, run two emulated Neos on a shared virtual
   clock and route each UART's SIR pulses to the other receiver. Use stock
   Beamer to send a known AlphaWord file in both Neo-to-Neo2 directions,
   then reopen it and compare the received bytes. This can qualify the
   emulated workflow; physical transceiver behavior still needs hardware.
   USB printing is resolved for this parity effort by the stock AlphaWord
   acceptance on both models; the MAME print comparison is optional.
3. Compare final-slot Manager uploads and earlier-system Manager workflows
   on the reference backend.
4. Qualify further system behavior where firmware depends on it, including
   low-power clock gating and additional bus-fault sources.

MAME names belong at compatibility boundaries, not in the new model API.
In particular, existing browser `asneo` records describe Neo2, not Neo.
Map legacy `asneo`/`asmaneo2` to `Neo2`, `asmaneo`/`asneo1` to `Neo`, and
`asma3k` to `3000` where those historical formats are actually supported.
Preserve their original storage as read-only migration backups.
The desktop's existing `--neo` flag also historically selects Neo2; do not
silently reinterpret it. An explicit `--model Neo|Neo2|3000` interface avoids
that ambiguity while old flags can retain documented compatibility behavior.
