# Vendor Control Panel diagnostics

Control Panel contains factory tests, rather than a general firmware self-test.
The menu is gated by Ctrl+Command+left Shift at applet focus time. This gesture
was identified statically; the regression below invokes a self-contained test
routine directly and does not qualify the menu gesture.

## What the tests do

Offsets identify the NEO Manager 3.9.3 Control Panel image below. Static findings
describe vendor intent; only LCD RAM has been executed in this new regression.

| Diagnostic | Behavior | Emulator value / limits |
|---|---|---|
| LCD RAM (`3B2E`) | Writes incrementing bytes across eight pages of both 132-column controllers, resets addressing, discards one dummy read per page, compares every byte, returns 2 for pass or 3 for mismatch. | Strong automatic coverage of the actual CPU/bus/device path. Added here. |
| LCD display (`3678` vicinity) | Draws black, blank, horizontal and vertical stripe screens; asks a person to judge them. Sweeps contrast and restores it. Factory trim can attempt a flash write. | Exact pixel tests are useful; existing parallel/firmware LCD suites already cover rendering and raster operations. Do not answer the vendor prompts automatically and call that display validation. Analogue contrast quality is not represented by pixel equality. |
| Keypad (`33D2`) | Draws key labels and clears them as distinct key events arrive; succeeds after counting 79 distinct key codes. | Useful future native input/matrix coverage, with explicit expected keys and modifier/release assertions. Counting vendor events alone does not establish correct key mapping. |
| Neo LED (`3540`) | Changes GPIO output states and asks whether the LED is green, yellow or off. | GPIO/output transitions can be checked if the board model exposes them; supplied answers would not prove LED behavior. |
| A/D calibration (`30FC`) | Reads saved battery calibration. When absent, requests AC with batteries removed, measures GPIO transition timing, bounds the result, calibrates and rereads it. | Requires an independently specified analogue/timing fixture. The calibration path attempts persistent writes; not added as an ordinary pass test. |
| Hub circuit (`3EAA`) | Configures GPIO, toggles an output and polls a response input through 100 cycles, rejecting missing/late transitions. | Needs a real modeled response circuit or an explicit electrical peer fixture. Forcing its status input would only test the vendor loop. |
| Wireless (`3D4C`) | Sends a connection request for `NEO 2 Factory Test` and polls received status, with bounded retries in the vendor code. | Requires a defined radio/server peer. Does not validate an arbitrary wireless network. |
| USB printing (`4006`) | Prompts for a printer, runs system events and waits for printer state changes/disconnection. | Needs a USB printer peer and protocol assertions. Existing D11 tests cover component behavior, not this printer workflow. |
| IR printing (`415A`) | Initiates the system's IR printer search and waits for the applet's completion state. | Requires an IrDA printer peer. |
| Charge cut-off FET (`41C2`) | Requires AC, no USB/hub cable and alkaline batteries; toggles charge control, measures two voltages, requires the charging measurement to exceed the cut-off measurement by at least 200 mV, then waits for AC removal. | Analogue power/charger fixture required; not a useful unqualified emulator pass. |
| USB slave (`3F86`), PS/2 (`3FC6`), AS3000 serial print | Print “Not Implemented” and return the skipped status. | No hardware coverage to import. |

Availability varies by platform/radio detection. Run All Diagnostics orchestrates
these tests and exports their summaries to the clipboard; it adds no independent
hardware oracle.

## Original LCD RAM regression

Provide the original private applet as well as the normal MAME `asneo` ROMs:

```sh
python3 devices/st7565/control-panel.py \
  --mame /path/to/neodiag --rompath /path/to/private/roms \
  --control-panel /path/to/ControlPanel.OS3KApp \
  --output /tmp/control-panel-lcd-new
```

Alternatively, add `--control-panel /path/to/ControlPanel.OS3KApp` to
`devices/st7565/st7565test.py` to run it after the existing two LCD suites.
The ROM directory follows MAME layout: for example,
`/path/to/private/roms/asneo/os3kneorom.os3kos`. Output directories must be new.
The optional input never changes the default firmware-free runner's requirements.

The runner rejects images other than the 27,412-byte Control Panel with SHA-256
`503e2aaa9ebdb85b7a693d0c75f8e1687da6cef16411cc27d66915cbae28c3f6`.
It reads offsets `3B2E..3C39` from that input and executes the **unmodified
268-byte routine** at scratch RAM `60000`. This routine contains no external
calls and needs neither applet installation nor A5 data initialization. The
fixture masks interrupts and abandons firmware execution in disposable RAM;
it does not rely on a boot delay or a menu/font reader. No vendor executable
bytes are included in this repository.

Four ordered cases run: clean, one corrupted left-controller read, one corrupted
right-controller read, then clean again. Each waits for a return-PC predicate
with a 120-frame deadline; the process also has a 60-second host deadline.
The two failure cases XOR bit zero of the first **compared**, rather than dummy,
data read through a memory tap. Normal cases have no read modification.

Assertions independently check:

- Native status: 2 for clean cases, 3 for each injected fault; exactly one
  injection in each fault case.
- Per controller: 1,056 native data writes, 1,064 native data reads (eight dummy
  reads), and 48 native addressing command writes.
- All 2,112 normal-page RAM bytes against an independently expressed incrementing
  pattern, including controller/page boundaries and byte wrap.
- Both untouched icon pages against separately seeded alternating-bit sentinels.
- Three identical raw RAM captures on successive frame callbacks after return.
- A balanced return stack and sentinels surrounding the routine's stack use.

Read taps log returned bus values, including the deliberate corruption. RAM
captures read MAME save items without consuming the LCD data latch. The test
does not use screenshots, fonts, a model, or captured output to build expectations.
It preserves `bus.tsv`, `assertions.tsv`, 24 controller RAM captures, stdout,
stderr, commands, input/emulator SHA-256 identities, and artifact hashes. Logs
and disposable configuration/NVRAM remain outside Git.

## Validation and bounds

On 2026-11-20 the new four-case test passed all 64 assertions, including both
negative controls. The combined runner also passed the existing 64-check
parallel-bus suite and the Neo firmware snapshot/drawing/raster suite. Private
artifacts: `/tmp/control-panel-lcd-suite`.

The tested executable was the existing local `mame/neodiag` build, identified
by SHA-256 in the run manifest. The inspected source checkout was
`ca1dc90ea59c89c2c5d35389dbb1fda7357f9fa6`; this is not a claim that an older
local binary was rebuilt from that exact revision. The supplied system ROM was
the July 2013 Neo update package; exact system and small-ROM hashes are recorded
in the run manifest.

This qualifies the selected native routine against the emulator, not the full
Control Panel UI, all factory tests, physical LCD timing, RAM fault exhaustiveness,
or analogue hardware. Other applet versions are deliberately rejected until their
routine boundaries and contracts are separately reviewed.

Revalidated 2026-12-06 with the local `mame/neodiag` executable:
67 parallel-bus checks, the firmware snapshot/drawing/raster suite, and all
64 Control Panel assertions passed. The firmware-free interrupt, D11 and two
USB/IP regressions also passed against `mame-usb` at `6a7b11dffbd` plus the
pending recovery changes. The Neo executable SHA-256 was
`e2f3679362672b8e9ee2ace4260cebd63105a09c813192e88d51b9d7db015ac8`.
This validates that executable; it does not claim a fresh source rebuild.
Private run artifacts remain under `/tmp/mame-lcd-review-ecv78svl/results`.
