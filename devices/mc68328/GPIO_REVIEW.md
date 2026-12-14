# EZ328 USB GPIO comparison

Reviewed 2026-12-14 against SamDelorean/mame-as3k
[`29043a1e35a9ff20c1bb2c3f05d72341ff7efccc`](https://github.com/SamDelorean/mame-as3k/tree/29043a1e35a9ff20c1bb2c3f05d72341ff7efccc),
particularly `src/devices/machine/mc68328.cpp`, `alphasma3k.cpp`, and
[`R10_PDIUSBD11_I2C_HW_20261101.md`](https://github.com/SamDelorean/mame-as3k/blob/29043a1e35a9ff20c1bb2c3f05d72341ff7efccc/docs/as3k/R10_PDIUSBD11_I2C_HW_20261101.md).
The starting BetaWise MAME integration was `d8bdcd36d65`.

## Retained changes

Sam's EZ328 Port E callbacks propagate direction and selection changes as well
as data writes. Our old AS3000 direction-register write tap bypassed that gap
only for PEDIR. It ignored PEDATA/PESEL effects on the bus. Port E output reads
also returned the latch unconditionally, hiding an external low during a slave
ACK when SDA was configured output-high.

Port E now reports the updated drive level on direction/data/selection writes.
Selected inputs and unselected GPIO drivers are represented as released high;
this is an output-drive convention, not a claim about an external pull-up.
Reads still resolve input callbacks and pull-ups independently. For output-high,
an external input callback can pull the sampled pin low. With no external input,
the high latch remains high even if the internal pull-up is disabled. This
corrects a corner case in Sam's implementation, which falls back to PEPUEN for
output-high reads without an input callback.

Port F notifies an output callback when a direction or GPIO-selection change
activates a preloaded output. The selection case extends Sam's direction fix.
Existing non-EZ MC68328 callback/readback behavior is unchanged. The reference is
[MC68EZ328 User's Manual](https://www.nxp.com/docs/en/reference-manual/MC68EZ328UM.pdf),
sections 7.1, 7.2.5 and 7.2.6: direction and selection control the pin driver,
and Port E data reads report actual pin state.

The AS3000 now binds normal Port E callbacks instead of a memory write tap.
A callback samples both updated GPIO drive levels together, rather than issuing
sequential partial SDA/SCL updates. This avoids synthetic I2C START/clock edges
when one register write changes both pins. The existing D11 packet model and
external USB/IP helper are retained.

## PF2 RESET_N connection rejected for now

Sam connects PF2 directly to active-low D11 RESET_N, citing original manufacturer
sources. Those original sources and independent board continuity evidence were
not available for this review. His report alone is not enough to establish the
connection for the firmware/board used here.

A temporary direct connection with level-sensitive reset passed controller and
CPU-register reset tests, but **failed stock main-ROM USB enumeration**. With
fresh disposable NVRAM, System 3.01 reached its native updater prompt, then left
PFDIR=94, PFDATA=00 and PFSEL=F5 while trying to initialize USB. Thus PF2 was a
selected output held low. The direct mapping kept the D11 reset and unable to
ACK its I2C address; the bridge timed out waiting for SoftConnect. SmallROM
recovery alone passed and would have missed this regression.

Removing that connection and the experimental reset model restored main-ROM
enumeration as 081e:bd04. SmallROM 081e:bd01/Manager 0220 handshake passed again. Neither the PF2 binding
nor the unused RESET_N API is part of the retained implementation. No inference
of an inverter, polarity change or firmware workaround was introduced.

Before connecting PF2, establish the actual net and polarity through board
continuity or an independently reviewed schematic, then reconcile the normal
System 3.01 and SmallROM sequences. PF2 is multiplexed with CLKO on the EZ328;
the register name alone does not establish its board use.

## Reproduction

Set `MAME_SOURCE_ROOT` to the modified MAME checkout. Build the combined emulator:

```sh
make -C "$MAME_SOURCE_ROOT" -j2 SUBTARGET=mame OPTIMIZE=1 NOWERROR=1 \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
python3 run.py
python3 tests/usb/gpio.py --mame "$MAME_SOURCE_ROOT/mame" \
  --rompath "$MAME_SOURCE_ROOT/roms"
```

The component runner compiles the production GPIO methods into a small fixture,
checks E direction/data/selection, external SDA, input pull-ups, F preloaded
outputs and unchanged legacy behavior, and drives the production D11 I2C engine.
The native test drives the CPU's real register map and board callbacks. It checks
I2C ACKs, D11 configuration, bus-reset interrupt readback, output-high SDA ACK
sampling, and data/selection changes. The native test requires local TCP sockets,
original AS3000 SmallROM/System 3.01 ROMs and the LCD character ROM. It uses a
fresh temporary working directory and `-noreadconfig`; no ROM patch, saved user
session, applet injection, screenshot or model inference is used.

Original GPIO handlers fail the new component test's direction/selection
assertion. New handlers pass. This is a bounded production-method test, not a
claim of complete GPIO electrical behavior or silicon validation.

## Validation results

Native combined MAME build and `-validate` passed. `python3 run.py` passed
the GPIO/interrupt production-method fixtures, D11 controller suite and both
USB/IP transport cases. The native CPU-register GPIO test passed. Original
System 3.01 main-ROM enumeration (081e:bd04) and SmallROM recovery
(081e:bd01 plus Manager protocol 0220 handshake) passed with fresh flash/RAM.
Neotools version/free-space queries, listing and HelloWorld installation
passed over the packet bridge. Exact applet bytes persisted in flash_micron,
and the applet launched with fresh SRAM and the expected LCD DDRAM greeting.
These tests do not validate physical USB or Linux VHCI attachment.

The firmware enumeration runner checks original ROM SHA256 identities:
SmallROM 479adbe2f873da053046a749f95d2c86eeada23df442237a613b09e9780fd874;
System 732dca63399d883071ce41cc07ad352fa19c506b7b8c307ace16d5c53e6f8708.
The existing MAME `tests/alphasmart/recovery.py` runner was used for both modes,
with `-noreadconfig` added in a disposable runner copy; it was not edited in
the MAME working tree. The prior neotools installation procedure was reused
against the newly rebuilt executable, not the historical flash build.

BetaWise top-level submodule initialization and the separately built pinned
toolchain passed. After the final code changes, `make clean`, `make all` and
`make check-all` passed, including all ten Neo cases and all seven AS3000
cases. Neo checks used local glyph/RAM and independent graphics assertions;
no screenshots were sent to a model. Pre-existing BetaWise edits were preserved.

Because Palm uses Port F callbacks, a combined AS3000/Palm target was built
with the same final GPIO sources. A matching baseline executable used only
`mc68328.cpp` from `d8bdcd36d65` as an independently compiled object, linked
before the optional-device archive. Both used the same remaining objects,
headers and options. The new header accessor is inline and adds no state.
No source replacement or test instrumentation was added to either build.
Using the existing `palm/compare.py` procedure and local ROMs, all six runs
exited normally. All 27 raw screen checkpoints (nine each for palmiii, palmiiic
and palmm100) and all three sampled CPU/interrupt traces were identical.
The firmware identities and bounded coverage are documented in
[palm/README.md](palm/README.md). Raw captures were temporary and removed after
comparison; matching checkpoints are compatibility evidence, not proof of
complete Palm behavior or analog GPIO accuracy.
