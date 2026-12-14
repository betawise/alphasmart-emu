# Shared MC68328 / MC68EZ328 GPIO fix

Reviewed 2026-12-14. The dedicated upstream branch is `fix/mc68328-gpio`,
based directly on mamedev/mame `296d44749f3`. It changes only
`src/devices/machine/mc68328.cpp` and `.h`. AlphaSmart USB driver changes,
timer/interrupt changes, flash devices and private firmware are not included.

## Manual comparison and port audit

The audit covers every implemented GPIO port; neither chip has H, I or L.

| Port | MC68328 | EZ328 | Preserved behavior |
| --- | --- | --- | --- |
| A | PASEL selects GPIO | SCR.WDTH8 selects all eight pins | Reset values and existing unbound-input fallback |
| B, C | Direction/data/selection | Direction/data/selection | Existing unbound-input fallback; C release-high notifications |
| D | Direction/data, interrupt inputs | Direction/data, interrupt inputs | No GPIO select register in this model; pull-up fallback, input interrupt path and DATA-write edge acknowledgement |
| E, F, G | Direction/data/selection/bias | Direction/data/selection/bias | Existing bias interpretation and dedicated-function read handling |
| J | Direction/data/selection | Absent | Existing unbound-input fallback |
| K, M | Direction/data/selection/bias | Absent | Existing pull-up fallback |

References: [MC68328UM](https://www.nxp.com/docs/en/reference-manual/MC68328UM.pdf),
section 7 (operation 7.1 and register descriptions 7.5.1–7.5.10), and
[MC68EZ328UM](https://www.nxp.com/docs/en/reference-manual/MC68EZ328UM.pdf),
Rev. 1 11/98, sections 7.1–7.2.7 and 3.2.1 (SCR.WDTH8).
Both describe direction/selection controlling the preloaded DATA latch and
reads reporting pin levels, including outputs. EZ Port A selection now follows
both setting and clearing WDTH8, notifying consumers of both transitions.

Shared drive/read helpers cover A–G and original-only J/K/M. Port D keeps its
interrupt side effects outside the helper. The helpers precede Port A because
they now serve the complete group. No GPIO processor-type checks are needed.
Existing reset values, reserved-bit handling, bias interpretation and
unselected peripheral reads are preserved. This does not complete currently
unmapped bias registers or dedicated peripheral mux emulation. In particular,
EZ F bits 6–3 have pull-down controls; their existing model is unchanged.

### Device consumers

- AS3000: A keyboard matrix, C LCD data/control, E USB and D keyboard input.
- Palm III (original MC68328): F ADC controls and C/D input pins.
- Palm IIIc (EZ328): B ADC enable, C keyboard rows, D columns and G hardware ID.
- Palm m100 (EZ328): B keyboard rows, D columns, G hardware ID/ADC enable and
  E hardware sub-ID.
- PLS1000 (original MC68328): J keyboard bank selection and D key inputs.
- Cow Tipping, Sony Clie and IQ Unlimited instantiate EZ328 but have no GPIO
  callbacks in their current drivers. They are build/configuration coverage,
  not demonstrated working firmware systems.

## Digital pin contract

Direction, data and selection writes update attached GPIO consumers. Enabling
an output immediately drives its preloaded latch. Disabling GPIO drive reports
high/released through the existing line-callback interface. That convention is
not a read-side pull-up: an unconnected input still uses its existing bias value.

A local output-low wins over an external high/released level. An external low
can pull an output-high line low. With no pin-input callback, outputs read their
latch even when the internal pull-up is disabled; inputs use the existing bias.
This is digital wire resolution, not an analog contention/drive-strength model.
It preserves the convention used by existing board callbacks such as the Palm
IIIc status inputs. Treating their high value as an unconditional override of a
local output-low changed sampled firmware traces; the final implementation
retains local-low dominance and has explicit coverage for this case.

Whole-port callbacks deliver simultaneous pin changes without sequential
false I2C edges. The generic component test uses no AlphaSmart code and
requires no private ROM.

### Whole-port and pin callbacks

All implemented ports expose `out_port_a()`-style byte-wide callback binders
alongside the existing `out_port_a<Line>()` pin binders. A–G are available on
both devices; J/K/M belong to MC68328. This follows the byte-wide output
callback pattern in MAME's MC68HC05 and MC6846 devices while preserving the
DragonBall's existing pin bindings.

The shared output helper sends one complete drive vector before the pin
notifications for each DATA write or changed direction/selection register.
An unchanged direction/selection write sends neither form. Released inputs
and unselected pins are represented as high; the vector is not an external
pin read and does not imply enabled pull-ups. A bus consumer must use the
whole-port callback to interpret simultaneous signal changes atomically.
Independent pin consumers retain the existing notification semantics.
Port D still handles interrupt acknowledgement outside the helper.

## AlphaSmart motivation and separate integration

The AS3000 firmware emulates open-drain I2C on PE1/PE2 by holding the data latch
low and changing direction. The prior driver write tap handled only PEDIR.
A whole-port GPIO callback now covers data and selection changes as well,
delivering SDA and SCL together without artificial intermediate I2C edges.
The SCL input callback also reports the clock wire, not just VBUS/pull-up
presence.
These board changes remain on `alphasmart`, separate from the generic branch.
The D11 controller test checks low and released SDA/SCL independently.

The original comparison used SamDelorean/mame-as3k
[`29043a1`](https://github.com/SamDelorean/mame-as3k/tree/29043a1e35a9ff20c1bb2c3f05d72341ff7efccc),
particularly its GPIO handlers and
[USB report](https://github.com/SamDelorean/mame-as3k/blob/29043a1e35a9ff20c1bb2c3f05d72341ff7efccc/docs/as3k/R10_PDIUSBD11_I2C_HW_20261101.md).
The consolidation keeps its useful direction/selection observations, removes
the device-type gates, shares GPIO logic and corrects output-high fallback when
there is no external input callback and no enabled pull-up.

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

## Generic reproduction

Point `MAME_SOURCE_ROOT` at the dedicated upstream branch and run the
firmware-free production-method test:

```sh
python3 -m unittest discover -s devices/mc68328 \
  -p test_mc68328_gpio.py -v
```

The fixture compiles the actual handlers for A–G/J/K/M and tests preloaded output
activation, direction and selection release, actual input/output levels,
missing-callback fallback and input bias. For every port it compiles both
header callback overloads and checks exactly one whole-port notification for
multi-pin DATA/direction/mux changes alongside the retained pin callbacks.
It also checks unchanged-register suppression and EZ SCR whole-port updates.
It requires no type-query shim or AlphaSmart D11 dependency.

For real CPU devices, build a reduced Palm target from that same checkout:

```sh
make -C "$MAME_SOURCE_ROOT" -j2 REGENIE=1 SUBTARGET=gpiopalm OPTIMIZE=1 NOWERROR=1 \
  SOURCES=src/mame/palm/palm.cpp,src/mame/brainchild/pls1000.cpp,src/mame/misc/cowtipping.cpp,src/mame/sony/clie_db.cpp,src/mame/vtech/iqunlim.cpp
python3 devices/mc68328/gpio-registers.py \
  --mame "$MAME_SOURCE_ROOT/gpiopalm" \
  --rompath devices/mc68328/palm/roms
```

`gpio-registers.py` checks the private ROM identities documented in
[palm/README.md](palm/README.md). It drives actual CPU registers in fresh,
disposable machines, checks the real CPU type, and exits after its assertions.
Palm III (MC68328) exposes PF7 ADC chip-select through a save item; that
independent peripheral state proves direction/selection callbacks reached the
board. Palm IIIc (MC68EZ328) uses a different ADC interface and exposes PF7 as
an external sync-port input, so that test checks its actual status-pin readback
with input, output-low and output-high configurations. The register suite also covers m100, all mapped ports, native keyboard row/column
state, ADC enable and hardware-ID request release. The original core fails the Palm III test
because enabling a preloaded low output leaves ADC chip-select stale.

For compatibility replay, use the existing `palm/compare.py` against matching
before/after Palm builds from the same upstream base. Run all three machines
(Palm III, IIIc and m100) with their existing input sequence. Compare all nine
raw screen checkpoints and sampled CPU/interrupt traces per machine; matching
blank screens alone are not proof of full operation. No model inference is
used, and no guest ROM or firmware is patched.

## AlphaSmart integration reproduction

Use the `alphasmart` integration checkout and a combined AS3000/Neo build:

```sh
python3 run.py
python3 tests/usb/gpio.py --mame "$MAME_SOURCE_ROOT/mame" \
  --rompath "$MAME_SOURCE_ROOT/roms"
```

The native GPIO/I2C test requires local sockets and disposable AS3000 state.
Original main-ROM and SmallROM enumeration/Manager tests, neotools native
installation and fresh-SRAM persistence acceptance supplement this test.
The stock firmware identities used for those checks are:

- SmallROM SHA256 `479adbe2f873da053046a749f95d2c86eeada23df442237a613b09e9780fd874`.
- System 3.01 SHA256 `732dca63399d883071ce41cc07ad352fa19c506b7b8c307ace16d5c53e6f8708`.

All emulator runs use disposable flash/RAM/configuration, an isolated working
directory and `-noreadconfig`. They do not exercise physical USB, Linux VHCI
attachment, analog contention or every peripheral mux combination.

## Expanded validation, 2026-12-14

The production fixture exercises every port, preloaded latch activation,
direction/mux release, external-low readback, local-low dominance, fallback
bias, whole-vector observations, D edge acknowledgement, and EZ SCR selection.
The native register runner checks real MC68328 and EZ328 devices and independent
Palm board state, using private ROMs identified in [palm/README.md](palm/README.md).

The PLS1000 test uses a disposable, generated idle ROM (reset vectors and a
self-branch), not a private or patched stock ROM. It drives the actual J/D
keyboard wiring and verifies left/right selection and direction/mux release.
Stock PLS1000 firmware was unavailable, so stock boot compatibility is untested.

```sh
python3 devices/mc68328/pls1000-gpio.py --mame "$MAME_SOURCE_ROOT/gpiopalm"
python3 devices/mc68328/gpio-registers.py --firmware \
  --mame "$MAME_SOURCE_ROOT/gpiopalm" --rompath devices/mc68328/palm/roms
```

Matching before/after replays on both checkouts retain all 27 raw Palm screen
checkpoints. Palm III and IIIc also retain exact sampled CPU/interrupt traces.
The strict trace comparison fails for m100, deliberately recorded rather than
relaxing that comparator: firmware enables G2 through selection during its
hardware-ID probe, but the old selection handler never asserts the board's ID
mux. The corrected notification supplies inverted ID 0x05 (D low nibble 0x0a)
and changes the subsequent CPU path/interrupt mask. Both versions later
release G2. Isolated replacement builds ruled out SCR and D readback, and
restoring the old G drive handlers restored the old interrupt-mask behavior. A
stock-ROM test observes the actual firmware ID read and requires G2 to be
asserted with D low nibble 0x0a, followed by release and idle keyboard input
at frame 300. The pre-expansion baseline fails the ID-value assertion; both
updated checkouts pass. The probe does not alter guest RAM or registers.

Validation results and final commit references are summarized with the change.
These are bounded digital-model tests, not analog or physical USB validation.
No firmware, executable or raw capture is committed. Raw comparison data is
disposable; Neo checks use local RAM/glyph/pixel assertions without inference.

Final results:

- Dedicated upstream build includes Palm, PLS1000, Cow Tipping, Clie and IQ
  Unlimited; build and configuration validation pass. The combined integration
  build and Palm integration build pass.
- Both source checkouts pass the production-handler fixture. Both native
  builds pass register/board assertions on Palm III, IIIc and m100, including
  EZ SCR selection in both directions. The upstream PLS1000 synthetic-ROM
  board probe passes.
- Both stock m100 firmware probes pass, and the saved pre-expansion upstream
  binary fails the new ID-read assertion as expected. The strict replay
  comparator still reports the documented m100 trace difference; all screen
  checkpoints match on both branches.
- Integration component tests (GPIO, interrupt, D11 and USB/IP), native AS3000
  GPIO/I2C, main-ROM HID enumeration, SmallROM/Manager handshake, and isolated
  neotools HelloWorld install/exact flash persistence/fresh-SRAM launch pass.
- BetaWise top-level submodules are initialized; the separate pinned toolchain
  build, `make clean`, `make all` and `make check-all` pass, including ten Neo
  and seven AS3000 cases. Unrelated pre-existing BetaWise edits are preserved.

The shared GPIO region is identical in both source checkouts; AlphaSmart board
wiring remains separate. No GPIO processor-type checks were introduced. The
unrelated existing timer check was preserved. Firmware-dependent replay is
bounded coverage; firmware boot of the callback-free skeleton drivers remains
untested for lack of suitable local firmware. Stock PLS1000 BIOS and Algebra
cartridge/input coverage are documented in [STOCK_REPLAY.md](STOCK_REPLAY.md).

## Whole-port callback validation, 2026-12-14

- Both checkouts pass the production-handler test for A–G/J/K/M, compiling
  both callback overloads and checking all eight levels, one vector per
  update, retained pin notifications, release and unchanged-register behavior.
  A negative control that emits a vector per pin is rejected.
- The dedicated upstream target builds all five consumer drivers. Native
  Palm III/IIIc/m100 register/board and stock m100 ID assertions pass on both
  branches; the PLS1000 synthetic-ROM J/D probe passes upstream.
- Against the immediately preceding binaries, both branches preserve all 27
  Palm pixel checkpoints and sampled CPU/IRQ traces, plus all ten stock m100
  setup/Date Book checkpoints and traces. The upstream target also preserves
  both stock PLS1000 BIOS checkpoints and all nine Algebra Study checkpoints,
  including CPU/IRQ samples and native input timing. These exact comparisons
  preserve the previously reviewed screens; no new screen oracle was derived.
  The existing integration Palm target omits PLS1000, so its PLS1000 probe is
  not runnable; the dedicated upstream target provides that coverage.
- Integration component tests, native AS3000 GPIO/I2C, SmallROM enumeration
  and Manager handshake, main-ROM enumeration, and neotools installation,
  exact flash persistence and fresh-SRAM launch pass. Concurrent integration
  builds initially interfered with a shared archive; sequential rebuilds
  pass. Socket-dependent tests pass with required loopback access.
- Initialized top-level submodules and separately built the pinned toolchain.
  Required `make clean`, `make all` and `make check-all` pass, including ten
  Neo and seven AS3000 cases. Unrelated BetaWise edits remain untouched.
