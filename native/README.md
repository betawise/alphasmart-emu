# AlphaSmart Emulator

The wxWidgets application runs the original Neo, Neo2 and AlphaSmart 3000
firmware using Dirk W. Hoffmann’s [Moira 68k CPU core](https://github.com/dirkwhoffmann/Moira).
It starts at the 68000 reset vector. The firmware handles
keyboard scanning, text editing, display updates and USB requests.

## Build and run

On Debian the desktop needs a C++20 compiler, CMake, Boost headers and
wxWidgets 3.2. The optional checks use Python 3.11 and Pillow. From this
directory with the pinned Moira sources described below, run

```sh
sudo apt install build-essential cmake libboost-dev libwxgtk3.2-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
cmake --build build -j2
build/alphasmart --model Neo2 --firmware "../../Ghidra/Alphasmart Neo/SmartApplets"
build/alphasmart --model 3000 --firmware ../../mame/roms/asma3k
```

Without arguments, choose a firmware folder from **File**. Each model
needs its own private files with the names below.

| Model | Required inputs |
| --- | --- |
| Neo / Neo2, System 3.15 | `smallos3kneorom.os3kos`, `os3kneorom.os3kos`, `alphawordplus.os3kapp` |
| AS3000, System 3.01 | `smallos3krom.os3kos`, `os3krom.os3kos`, `alphawordplus.os3kapp`, `ks0066_f05.bin` |

For AS3000 the LCD font can also be in the sibling `ks0066` directory.
Use `--model Neo`, `--model Neo2` or `--model 3000` with `--firmware DIR`.
The historical `--neo DIR` still selects **Neo2**; `--as3000 DIR` still
selects 3000. These aliases do not reinterpret existing sessions.
Both Neos also accept MAME's `smallos3kneorom-2005.os3kos` filename.
Either Neo hardware profile can load either known SmallROM. On 2 MiB
hardware, System 3.15 reserves the final 64 KiB when the loaded SmallROM's
revision tens byte at flash offset `0x414` is zero; otherwise its native
ceiling is the flash end. The updater's compatibility segment is preserved
regardless. USB hardware does not change with the firmware selection.
The qualified USB pairs use the original SmallROM on Neo and the newer
SmallROM on Neo2; mixed pairs are qualified for offline boot and editing.
With **fresh memory**, answer **Y** to the battery question, then press
**Enter** at the restart prompt. Wait for AlphaWord Plus to finish opening
File 1. Do not use this recovery sequence on a document you want to keep.

Click the LCD to focus it. The desktop sends key transitions to the
emulated switch matrix. Short taps last at least 75 ms of guest time.
Use the **Device** menu to pause, run at up to 4× speed or restart.

| Key | Neo / Neo2 | 3000 |
| --- | --- | --- |
| F1–F8 | File 1–8 | File 1–8 |
| F9 | Applets | Print |
| F10 | Send | Spell Check |
| F11 | Spell Check | Find |
| F12 | Find | Clear File |
| F13 / F14 | Clear File / Print | Clear File / Print |
| Keypad Enter | Return | Applets |

Open AlphaWord and choose **File → Install SmartApplet**. The desktop
disconnects external USB and uses an [in-process USB host](manager.cpp)
to ask the firmware to install the package on a copy of the session.
The firmware programs flash and registers the applet in RAM. After
verification the desktop restarts and saves the updated session.
Verification permits the firmware's longword-rounded length and two erased
bytes after a word-aligned package's footer; all payload bytes must match.
Cancellation or a failed transfer leaves the original RAM and flash intact.
This path needs neither neotools nor a USB/IP connection.

If an older build copied an applet into flash but it never appeared in
the Applets menu, select the identical package again. An already registered
copy is left alone. A different package with the same ID is rejected.
For installation from another machine see [Manager over USB/IP](#usbip-calculator-installation).

### Sessions

RAM and flash are saved on normal close, on firmware changes and via
**File → Save session**. A session reboots the firmware with those bytes.
CPU registers, USB connections and in-progress peripheral operations are
transient. Avoid closing during an update. Use one window per session.

The default file is under the wxWidgets user-local data directory, keyed by
the initial firmware image. The window title shows the path. Use
`--session FILE` for a separate document set, choosing a nonexistent path
for fresh RAM. **Save session as** switches to a copy. **Open session**
loads a saved file for the current firmware. The ASM1 format checks size,
firmware identity and a payload checksum. Sessions contain private firmware
and documents. Keep them out of version control.

### Computer USB

USB starts disconnected. Use **Device → Attach USB socket** or add
`--usb PORT` to a model command. Both transports use IPv4 loopback.
Use normal speed and finish recovery before the peer sends cable attach.

* **Neo** connects to a listening DUSB v1 host. Start that peer first.
  The ISP1763 handles device transactions. The desktop reports connection
  errors in its status bar. Reattach after disconnecting.
* **AS3000** listens for a D11P client. The PDIUSBD11 and firmware I²C
  driver handle transfers. A new client can connect after EOF.

### Linux USB/IP and neotools

Run one model at a time. The [bridge](usbip_bridge.py) uses Python 3.11+
and the bundled [USB/IP protocol](usbip_protocol.py). Both the emulator
and the bridge run as your regular user.
They use loopback ports 13240 (emulator) and 3240 (USB/IP bus ID `1-1`).
Use separate terminals in this directory for the two processes. In the
desktop terminal set a fresh session path for each test, for example
`session="$(mktemp -d)/test.asmstate"`.

For Neo, start the bridge first, then launch the desktop.

```sh
python3 -B usbip_bridge.py Neo2
build/alphasmart --model Neo2 --firmware "../../Ghidra/Alphasmart Neo/SmartApplets" --session "$session" --usb 13240
```

For AS3000, launch the desktop first, then start the bridge.

```sh
build/alphasmart --model 3000 --firmware ../../mame/roms/asma3k --session "$session" --usb 13240
python3 -B usbip_bridge.py 3000
```

Finish first boot and type exactly `ab` in blank File 1 before importing.
On the Linux client, install `usbip`, run udev and provide libusb access
to both AlphaSmart IDs. Disconnect physical AlphaSmart devices.

```sh
sudo modprobe vhci_hcd
sudo ./usbip-attach.sh
```

Leave the [import helper](usbip-attach.sh) running. The firmware disconnects
the keyboard (`081e:bd04`) and reappears in communications mode
(`081e:bd01`). Each change needs another kernel import. For a QEMU guest
with user networking, run the helper there with `10.0.2.2 3240` as arguments.
The bridge stays on host loopback. Stop the helper before stopping the bridge
to release the import. Use `usbip port` to check the assigned port.

Wait for keyboard mode (on AS3000, “Attached to PC”). Run the
[CLI check](check-usbip.sh) in another client terminal with the unmodified
neotools checkout at `e4a528f` on the Python path and its `neotools`
console entry point on PATH. **This replaces File 1.** Use only the
disposable session. For a local client with the sibling checkout run

```sh
PYTHONPATH="$PWD/../../neotools" ./check-usbip.sh --replace-disposable-file-1
```

The check requires a single virtual AlphaSmart, switches modes, verifies
the two typed letters, writes 1,334 bytes of multiline text and compares
the downloaded file byte for byte. Both Neo 2 System 3.15 and AS3000
System 3.01 passed again after the standalone board rewrite, using the
wxWidgets desktop on Xvfb and a Linux 6.1 QEMU client. The saved sessions
also contained all 1,334 bytes with firmware line endings and the document
terminator.
The older installed package also reports 0.3.6 but opens the input in
binary mode and sends bytes to a text converter. Its output failed the
comparison. Check the revision before writing real documents.

## Architecture

[alphacore](emulator.h) consumes byte arrays and elapsed 32,768 Hz ticks
on one owner thread. It exposes key transitions, monochrome frames, session
bytes and framed USB packets. [File loading](files.cpp), [TCP](socket.cpp)
and the [wxWidgets application](desktop.cpp) are separate targets. Configure
with `-DALPHA_DESKTOP=OFF` for the core and command-line runners without
wxWidgets or Boost. The browser supplies its own event loop and storage
through the [WASM adapter](web.cpp); external browser USB is not implemented.

Both boards use [the same idle scheduler](machine.h). When Moira is
stopped with no pending CPU work, it advances in two-cycle poll units
to the next crystal or timer tick, or AS3000 flash completion. An
unpropagated USB interrupt forces a normal poll interval. The
[idle test](idle-test.cpp) compares wake-up time, timer phases, USB frame
and flash state against repeated execution of the original STOP loop.

The core and desktop build without MAME. The paths under `mame/roms`
are examples of private input locations. The comparison tests run MAME
as a separate process. There is no MAME header override.

- [DragonBall](board/dragonball.h) models the clock dividers, timer and
  interrupt registers, calendar, periodic events and watchdog used by
  the two firmware images.
- [Neo flash](board/flash.h) decodes command cycles on the 16-bit bus,
  including the two byte lanes, bypass writes and bottom-boot sectors.
  [Media loading](media.cpp) maps the updater's padded 1 KiB transfers.
- [Keyboard](board/keyboard.h) builds a reverse HID map at boot from
  the supplied firmware. The scan matrix and HID table are at flash
  offsets `0x4c37b` and `0x4c32a` for Neo 3.15, `0xea49c` and
  `0xea04a` for AS3000 3.01. Other revisions may move the tables.
- [Neo USB](neo_usb.h) implements the ISP1763A device port. The
  [AS3000 D11](board/alphasmart_usb.h) uses I²C. Both expose packet
  transactions to the desktop and built-in Manager host.

To supply Moira yourself, configure a fresh build directory with
`-DMOIRA_SOURCE=/path/to/Moira/Moira`. Use the directory containing
`Moira.cpp` and `LICENSE` at [revision a029fe0](https://github.com/dirkwhoffmann/Moira/tree/a029fe02f748ada12db04375f336a6c195825e0f/Moira).
CMake checks the template before changing the 68000 address mask in
the build copy. Both machines use the 68000 instruction set. By default
this build also omits Moira's 68010 and 68020 handler tables and rejects
other CPU models. Configure with `-DMOIRA_68000_ONLY=OFF` to restore the
full model selector. This option is local to our CMake integration and
leaves the supplied sources untouched. See the [build and instruction
comparisons](benchmarks/cpu-comparison.md) for measurements and reproduction.

## Licensing

The first-party standalone emulator is [GPL-3.0-or-later](../LICENSE).
When distributing a build, make its corresponding source available and
include the notices CMake stages: `LICENSE-GPL-3.0`, `LICENSE-Moira`,
and `LICENSING.md`. See the [licensing overview](../LICENSING.md)
for their scope.

Earlier development builds used board headers from the AlphaSmart MAME
fork. The new models were written with the previous implementations,
[asneo-emu](https://github.com/SamDelorean/asneo-emu/tree/d3595f6e476fd490dac6122394cbc388f57b1c6d)
and [DANA-emu](https://github.com/SamDelorean/DANA-emu/tree/9660f03ee190f0982a83c4b6af19eacca2209c38)
as behavioral references. Those headers are no longer bundled or built.
The existing D11, LCD and USB/IP components come from our own work on
the AlphaSmart fork. Historical MAME patches live [outside the standalone
source tree](../patches/benchmarks).

## Validation

`acceptance`, `check-web.cjs`, `check-usb.py`, `check-restart.py`,
`benchmark.py` and `usbip_bridge.py` accept the public IDs `Neo`, `Neo2`
and `3000`. Historical lowercase `neo` retains its Neo2 meaning.
To exercise all three hardware profiles plus both mixed SmallROM boots:

```sh
python3 -B check-models.py build/board-tests/acceptance "$NEO2_FIRMWARE" \
  "$EARLY_SMALLROM" "$AS3000_FIRMWARE" --wasm build/web/alphasmartweb.js --usb --printer
```

The two firmware directories need Calculator as well as AlphaWord.
The script creates and removes private disposable fixtures under `build/`.
`--printer` compares stock AlphaWord's complete PCL output on both Neos,
including native reconnect, restart and applet installation. WASM also
checks that the 3000 rejects printer attachment.
`--flash-boundary` exercises a real firmware Calculator upload into each
model's final contiguous applet slot, rejects an oversized package, and
checks the protected tail and restart. For a private earlier Neo System
3.2, 3.4, 3.7 or 3.8 SC pair, `acceptance MODEL DIR --earlier-boot` checks
the battery prompts, AlphaWord HID typing, and reopening the saved document.
Supply an AlphaWord package compatible with the earlier System.
`--earlier-manager` also installs a compatible Calculator package, checks
the flash contents and duplicate handling, and verifies document reopen.
Those earlier USB drivers require Neo's ISP1161; Neo2 rejects the mismatch.
Add `--startup-applet FILE` for a universal package not already in the
AlphaWord-only flash to exercise saved-session WASM installation on all three.

The headless TCP tests use the sibling neotools checkout (tested at
`e4a528f`, version 0.3.6) and its PyUSB dependency. On Debian, install `python3-usb` and `python3-click`
for neotools. Run Python without `-O` so neotools checks data checksums.
These tests launch their own isolated in-memory guests. No physical USB
device, kernel USB/IP import, root privileges or saved session is needed.

```sh
(cd build && ctest --output-on-failure)
neo="../../Ghidra/Alphasmart Neo/SmartApplets"
classic=../../mame/roms/asma3k
build/acceptance Neo2 "$neo"
build/acceptance 3000 "$classic"
python3 -B check.py build/neo --mame ../../mame/mame
python3 -B check-restart.py build/acceptance Neo2 "$neo" ../../mame/mame
python3 -B check-restart.py build/acceptance 3000 "$classic" ../../mame/mame
python3 -B check-usb.py build/acceptance Neo2 "$neo"
python3 -B check-usb.py build/acceptance 3000 "$classic"
python3 -B check-usb.py build/acceptance Neo2 "$neo" --calculator
python3 -B check-usb.py build/acceptance 3000 "$classic" --calculator
```

[The restart comparison](check-restart.py) creates a disposable AlphaWord
document, installs Calculator through the guest USB controller and boots
the resulting session in each emulator. [The MAME replay](restart.lua)
uses physical matrix contacts and checks the Calculator tape in SRAM,
plus the AS3000 result row in DDRAM. Both models passed with the
local optimized AlphaSmart MAME build based on `afe1db66d7d`.
AlphaSmart Emulator also checks the result glyphs on both displays. The test needs the model-specific `calculator.os3kapp`.

[The integration runner](acceptance.cpp) boots both pinned images with
fresh RAM, verifies typed glyphs and document bytes, rejects a damaged
session, reopens the editor and types again. When `calculator.os3kapp` is
present it checks cancellation after a block, direct installation, a
duplicate selection and recovery of a flash-only copy left by the old
installer. It checks the saved document, launches Calculator after restart
and verifies `123 − 45 = 78` in RAM and on the display.
The separate `--calculator` TCP checks use neotools Manager to install the
package, reboot from saved bytes, launch it and verify the result in
the LCD and RAM. These checks use the library and omit kernel import.
On Neo, wait for USB configuration (bit 7 at `0x13d02`) followed by a
new firmware deadline at `0x4356` before the mode switch. The initial
USB loop at `0x41d458` in System 3.15 services requests for three RTC
seconds before returning to AlphaWord. Starting an upload in that loop
can interrupt the first block when AlphaWord takes control.

### USB/IP Calculator installation

Use a **separate disposable session** for each model. Start with AlphaWord
alone and type `ab` into File 1. Keep this fixture separate from the
document-write test. Use the bridge and Linux import helper above. On the
client use neotools at `e4a528f` and the correct model's Calculator package.
This writes flash and may cause a firmware reset.

```sh
./check-usbip.sh --install-disposable-calculator "$package"
```

This checks the initial applet list and runs `neotools applets install
--yes` without forcing replacement. Require “Finalized writing the applet”.
Stop the helper and bridge, then close the desktop normally. Restart both
the desktop and bridge in the model-specific order above, with the same
session file. Import again. On the client run

```sh
./check-usbip.sh --check-calculator "$package"
```

This checks ID 0xa002, name, version and length through `neotools applets
list`. Disconnect USB and open **Applets** (F9 on Neo or keypad Enter on
AS3000). Press Down and Return, then Escape to dismiss first-run help.
Enter `123-45` and Return. The paper tape should show 78.

For a repeatable check, use the saved session from immediately after the
installation, before launching Calculator. On the emulator host run

```sh
build/acceptance Neo2 "$neo" --calculator "$neo_session"
build/acceptance 3000 "$classic" --calculator "$classic_session"
```

The runner verifies every package byte in saved flash, boots the session
in memory, selects the versioned menu item and checks the expression and
result in both SRAM and the LCD glyphs. It never installs an applet or
writes the session. Tested with Neo Calculator 3.02 (24,544 bytes) and
AS3000 Calculator 3.01 (24,120 bytes). Both passed after the board rewrite,
including CLI verification after restarting the desktop and reconnecting
from a fresh Linux guest. Removal, upgrades, full flash and OS replacement
were outside this test.

### Experimental Unicorn comparison

The [Unicorn board prototype](benchmarks/unicorn.md#as3000-board-prototype)
remains an optional experiment, excluded from default builds. Set
`UNICORN_ROOT` to a Unicorn 2.1.4 package to enable its targets. CMake's
`ALPHA_LUA=ON` option builds the Lua test-runner frontend; the CPU backend is
selected separately. Build `alpha-lua-unicorn`, then either set
`ALPHA_RUNNER=/absolute/path/to/alpha-lua-unicorn` for the BetaWise launcher
or use its `EMU=unicorn` target. Moira remains the default. See the
[instruction exposure study](benchmarks/cpu-comparison.md#which-differences-matter-to-applets)
and [loopback tests](benchmarks/unicorn.md#shared-usb-transport).

### Experimental Musashi comparison

Moira remains the default desktop, Lua and Python CPU. For a headless comparison
use a clean, unpacked [Musashi 313ebf1](https://github.com/kstenerud/Musashi/tree/313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd)
alongside the pinned Moira tree. Supply both source directories locally.
Musashi and its bundled SoftFloat 2b have separate notices and terms in
`readme.txt` and `softfloat/softfloat.c`. The comparison build uses them
from the supplied tree. The default build has no Musashi dependency.

From this directory on Linux, set `MOIRA_SOURCE`, `MUSASHI_SOURCE`,
`neo` and `classic` to absolute paths. Both firmware folders need Calculator
as well as AlphaWord. Set `TMPDIR` to disk-backed scratch.

```sh
cmake -S . -B build/comparison -DALPHA_DESKTOP=OFF \
  -DMOIRA_SOURCE="$MOIRA_SOURCE" -DMUSASHI_SOURCE="$MUSASHI_SOURCE" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
  -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
cmake --build build/comparison -j1
ctest --test-dir build/comparison --output-on-failure
python3 -B compare-cpus.py build/comparison "$neo" "$classic" --trials 12
```

The two executables compile the same [bus and scheduler](machine.h).
The [Musashi adapter](musashi.cpp) switches process-global contexts at
instruction boundaries on one thread. It uses the 68000 ISA, a 32-bit
address mask, prefetch, address errors, trace and vectored interrupts.
A one-cycle execution budget lets Musashi finish the current instruction.
Interrupt entry may also execute the first handler instruction before
peripherals advance. STOP uses the shared board deadline when no IRQ is
asserted. The prototype has no debugger, script bindings or external TCP
transport. Its Manager tests use the board's in-process USB host.

The [comparison](compare-cpus.py) boots disposable devices, types and
reopens a document, installs Calculator and verifies its calculation
after restart. It compares complete flash at all three checkpoints and
RAM before installation and after reboot. It reports intermediate RAM
differences separately. Both runners then use the same AlphaWord session
for 31 full-frame comparisons and a timed 30-second typing workload.
The [instruction test](cpu-test.cpp) exercises two interleaved machines,
high addresses, byte lanes, arithmetic and vectored timer wake-up.
Its longer loop includes board scheduling. Timings are whole-process
medians in rotating order. Pass `--baseline PATH` to include a pre-change
`acceptance` binary in the typing runs.

#### Comparison on the development host

Both cores were built at `-O2` on Debian. These are medians of alternating
whole-process runs, in seconds. The fresh test runs each acceptance binary
with just the required firmware and LCD font in its input folder, omitting
Calculator. It answers recovery prompts, types A, saves, restarts and
types B. The typing test includes booting a saved editor and idle time.
The loop runs four million iterations of rotate, add, decrement and branch.

| Workload | Trials per CPU | Moira wall | Musashi wall | Moira CPU | Musashi CPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Neo 2 fresh and resume | 6 | 1.189 | 1.483 | 1.034 | 1.305 |
| AS3000 fresh and resume | 6 | 0.294 | 0.345 | 0.294 | 0.344 |
| Neo 2 typing | 16 | 0.392 | 0.472 | 0.392 | 0.472 |
| AS3000 typing | 16 | 0.140 | 0.156 | 0.140 | 0.156 |
| Arithmetic loop | 16 | 0.303 | 0.457 | 0.301 | 0.452 |

All 62 sampled frames matched. Flash matched throughout. RAM matched
before installation and after restart. Immediately after installation
only Neo byte 0x5d05 and AS3000 bytes 0x435d, 0x43b5 and 0x43d7 differed.
Their cause remains unverified. The check reports these offsets and fails
on differences outside them. A separate instruction trace measured
14/8/8/10 cycles on Moira and 14/6/8/10 on Musashi for the taken loop.
The second instruction is `ADD.L D1,D0`. Both computed the same checksum.
This comparison does not establish hardware timing accuracy.

The Moira acceptance executable matched the one built from 4cf7996
byte for byte with the same toolchain, flags and build directory.
Host load varied, so small timing differences between identical binaries
should be treated as noise.

### Headless speed comparison

See the [timings and experimental patches](benchmarks/README.md) for the
STOP, interrupt and LCD comparisons.

[benchmark.py](benchmark.py) needs GNU time and a disposable session
saved in AlphaWord containing only `ab` in File 1, with the cursor at
the end. It uses the sibling MAME executable by default. For a different
build pass `--mame PATH`. Point `TMPDIR` at disk-backed scratch.

```sh
python3 -B benchmark.py Neo2 "$neo" "$neo_session"
python3 -B benchmark.py 3000 "$classic" "$classic_session"
```

Both runners boot identical RAM and flash copies and press C 30 times,
starting at guest second 8. They check the document in RAM before every
keypress and after the last one. [MAME's script](benchmark.lua) uses its
emulated clock and keyboard matrix. The native runner uses the core's
32,768 Hz clock. Each result is the median of three 30-second guest runs
divided by whole-process wall time, including startup. CPU seconds are
the sum of user and system time. Peak RSS includes
shared mappings. This measures unthrottled headless execution without
USB or GUI drawing. The desktop targets real time or 4× fast forward.

Neo System 3.15 rebuilds its directory on the first boot after a Manager
installation. This adds about three guest seconds of active polling.
Use the same startup state for speed comparisons. The runner reports
the saved directory marker without changing it.

To reproduce all three states, run the following from this directory
with `TMPDIR` set to disk-backed scratch. The command needs the Neo
Calculator package. It generates disposable sessions with the same
File 1 text and removes them on exit.

```sh
(
    set -eu
    here=$PWD
    roms=$(realpath "$neo")
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    trap 'exit 1' HUP INT TERM
    (cd "$work" && "$here/build/acceptance" Neo2 "$roms" --mame-fixture)
    for state in original session editor; do
        echo "$state"
        python3 -B benchmark.py Neo2 "$roms" "$work/fixture/$state"
    done
)
```

`original` is the editor before installation. `session` is the first
restart, also used by [the MAME replay](check-restart.py). `editor`
is saved after the firmware returns to AlphaWord with Calculator installed.

### Manager document transfer

[The TCP test](check-usb.py) runs the same socket adapter as the desktop.
A Python adapter supplies USB control and bulk endpoints to neotools.
It uses the actual firmware descriptors, and carries packets over DUSB
or D11P. It never calls PyUSB discovery on the host. This checks the
neotools library through the emulated bus, excluding OS USB drivers
and the neotools command-line device discovery path.

| Stock firmware | HID → communications | Manager reply | File 1 readback |
| --- | --- | --- | --- |
| Neo 2 System 3.15 | `081e:bd04` → `081e:bd01` | `02 30` | Exact before and after restart |
| AS3000 System 3.01 | `081e:bd04` → `081e:bd01` | `02 20` | Exact before and after restart |

1. Boot AlphaWord Plus and type `ab` on the guest keyboard. For AS3000,
   wait for “Attached to PC” before switching modes. Sending the HID reports
   during initialization can trigger a firmware exception.
2. Use neotools to switch to communications mode. Enumerate again, check
   the Manager version and read the two typed letters from File 1.
3. Replace File 1 with 1,286 bytes of multiline text containing tabs.
   This spans a full 1,024-byte Manager block and a 262-byte final block.
   Read through neotools and compare every character.
4. Disconnect, restore the guest from its RAM and flash, and check the
   opening glyphs in the editor. Reconnect, repeat the handshake and
   read the entire document again through neotools.

Neo uses an ephemeral host port. AS3000 accepts `--port` for a free local
port, default 13240. The checks fail on missing acknowledgments, mismatched
firmware responses, transfer errors or timeouts. HID keyboard text sending
and physical device behavior remain unverified.

### Neo USB controller model

[The board adapter](neo_usb.h) implements automatic FIFO release and
validation on the 16-bit data port as described in sections 11.3.3–4 of
the [ISP1763A datasheet](https://www.st.com/resource/en/datasheet/isp1763a.pdf#page=91).
The firmware reads an entire OUT packet to release the buffer. Writing the
programmed byte count or a full IN packet makes it available to the host.

The one-byte HID SET_REPORT status stage is a **compatibility assumption**.
System 3.15 reads the report and writes DSEN with CLBUF without a separate
STATUS write. The neotools capture `usb_pcap/connection.pcapng` shows
successful one-byte HID control transfers on the bus but cannot establish
the internal register sequence. The adapter arms one status IN after this
specific read-and-release sequence. It leaves the payload, mode change,
protocol version and document processing to the firmware.

[Controller tests](usb-test.cpp) cover early, duplicate and unrelated
status requests, partially consumed packets, odd lengths and full-size IN.

CTest is firmware-free. [Board tests](board-test.cpp) exercise timer
acknowledgment, midnight and alarm interrupts, NOR command sequences,
erase boundaries and malformed firmware packages. The synthetic 68000 program distinguishes absolute
short GPIO from low SRAM and writes both LCDs above the 24-bit boundary.
It also checks timer read stability, repeated compares, masking, wrap, USB byte writes and AS3000 flash protection and erase geometry.

[check.py](check.py) uses the sibling BetaWise LCD reader and bitmap comparator.
It verifies the SHA-256 of each private input under the workspace's
`Ghidra/Alphasmart Neo/SmartApplets` directory, overridable with `--firmware`.
The three inputs are `smallos3kneorom.os3kos`, `os3kneorom.os3kos` and
`alphawordplus.os3kapp`. Never check them in. The optional MAME run uses
[parity.lua](parity.lua) with isolated flash, SRAM and configuration.

To run the native executable alone, give it the firmware directory, 1–43
lowercase ASCII letters or spaces, and a new path for the raw LCD record.
The checker runs this command in disposable storage and performs the pixel
assertions separately.

```sh
build/neo "/path/to/SmartApplets" "neo" /path/to/new-record.bin
```

## Boot and display evidence

[The board](machine.h) maps 512 KiB SRAM, 4 MiB NOR, two independent
[132-column LCD controllers](lcd.h), keyboard GPIO, VZ registers and the
ISP1763. [The AS3000 board](as3000.h) has 256 KiB SRAM, 1 MiB byte-wide
Micron flash and two KS0066 controllers driving a 40×4 character display. The clock scheduler advances peripherals at
instruction boundaries and can skip stopped CPU cycles to a crystal edge.
[The runner](main.cpp) checks ordered firmware states with bounded deadlines.

| Milestone | Observed result |
| --- | --- |
| SmallROM reset | PC `0x40042a` |
| System 3.15 | PC `0x46ffa2` |
| AlphaWord Plus | PC `0x470094` |
| Empty editor | Idle loop at `0x426752` after 186,269 crystal ticks |
| Default 23-character input | Document bytes at `0x1529c`, cursor at (138, 0) |

The display check verifies the cursor before invoking the real firmware
SetCursorMode trap on a temporary stack. It observes the return, samples
hidden-cursor DDRAM and flags three times, restores the original mode and
restores CPU state and scratch RAM. The expected 264×65 panel is constructed
from the requested text and the original System 3.15 fixed 6×16 glyphs.
The last row is the separate icon common. No terminal-font decoding is used.

The default line and a 43-character alphabet test matched the entire panel,
including blank areas. All three raw samples also matched the MAME replay
on both controllers. Both runs reported five NOR rejections at startup.
The MAME log showed three writes at flash offset 0x28 and two at 0xaaa.
The cause and hardware response remain unqualified.

## Limits

The tested desktop is Debian wxGTK. Other platforms remain unverified.
The AS3000 shares a subset of the VZ interrupt and timer implementation
with the Neo and approximates EZ GPIO and LCD timing, including the KS0066
busy flag at the reference controller clock. Moira raises a 68000 bus error
for the 3000 SmallROM's bus-monitor test aperture when the monitor is enabled.
The Neo cable-sense
pins and byte lanes follow observed firmware access patterns. The original
Neo's [ISP1161 device tests](../tests/usb/isp1161.md) cover the SmallROM
updater and selected single-buffer transfers. Lua exposes timed serial and
optical peers for both Neo UARTs; see the
[peripheral inventory](../NEO-PARITY.md#printing-and-communications).
The DragonBall models the PLL's sticky lock and watchdog reset; complete
low-power and cycle-exact behavior and other bus fault sources remain
unqualified. Agreement with MAME cannot establish physical accuracy.
The CPU timing test exercises RTC wake from STOP (including a masked
pending event), AS3000 read and write bus-fault frames, and open bus
immediately outside the monitored aperture.

## Optional Lua test runner

Build the headless [runner](lua.cpp) with `-DALPHA_LUA=ON` and the
`alpha-lua` target. It uses Boost and Lua 5.4. Set `LUA_SOURCE` to a Lua
5.4 source directory containing `lua.h` to compile the interpreter locally
instead of using a system development package. `-DALPHA_DESKTOP=OFF`
removes the wxWidgets requirement. Lua is never linked into the desktop.

`alpha-lua script.lua [args...]` runs trusted local scripts with standard
Lua libraries. The process owns one disposable machine. The `board` table
provides register and bus access, read/write taps, switch contacts, controller
RAM, Neo pixel output, USB sockets and a crystal-tick deadline. Bus taps
run synchronously. A PC change requested inside a tap takes effect after
the instruction finishes. Exit requests stop at an instruction boundary.
A Lua error fails the process. The host script supplies frame callbacks,
keyboard names, fixture paths and save policy. This subset does not
implement a general MAME plugin environment or graphical debugger.

`board.load("Neo"|"Neo2"|"3000", flashPath, ramPath, smallPath, systemPath,
appletPath, fontPath, usbPort)` selects explicit hardware. Supply prepared
flash or the two OS packages; optional paths may be `nil`. The old
boolean/argument-nine form remains for MAME compatibility.

`board.run(deadline, ...)` returns the current crystal tick when execution
exits, reaches the absolute tick deadline or encounters a listed PC before
an instruction. With no PC arguments the loop skips address comparisons.
An early stop can be at the initial PC. Check the full guest predicate
and advance past that point before waiting for the same address again.

A Lua write tap can call `board.pause()` to return from `board.run`
after the instruction that performed the store. Read flash with `board.storage(false)`
and battery-backed RAM with `board.storage(true)` there, outside the tap.
On Neo and Neo2, `board.printer(true|false)` attaches or detaches the
virtual printer. `board.printer()` returns the accumulated raw bytes.
`board.serial(channel, baud[, optical[, bits[, parity]]])` attaches a
timed byte-stream peer (baud zero detaches). UART1 defaults to wired NRZ
and UART2 to optical SIR; the default frame is 8N1. Pass `none`, `even`
or `odd` for parity. `board.serial(channel, bytes)` queues input;
`board.serial(channel)` drains output. Both return captured binary bytes.
The peer's baud rate is independent of the guest's UART configuration.
Call `board.run` again with the original deadline to finish the frame.
These byte strings are restart inputs. They omit CPU and peripheral state.

The test runner also accepts the original Neo's 2 MiB bottom-boot flash
and the [ISP1161 device port](board/legacy-usb.h) for single-buffer control,
bulk and interrupt transfers. This support is limited to the exercised
device modes. Host, isochronous and double-buffer operation are unverified.

## Native instrumentation and Python

[Instrumented](instrumentation.h) adds probes to a disposable machine without
introducing script or socket dependencies in the board core. Both
[Lua](lua.cpp) and the optional [Python extension](python.cpp) use it.
The desktop continues to use the ordinary machine.

| Operation | Lua | Python |
| --- | --- | --- |
| Run to an absolute 32768 Hz deadline or a PC | `board.run(tick, pc1, pc2)` | `cpu.run(tick, [pc1, pc2])` |
| Begin observing stack writes | `board.stack(first, last)` | `cpu.begin_stack(first, last)` |
| Finish and return the stack low-water address | `board.stack()` | `cpu.end_stack()` |
| Arm a read or write stop | `board.watch(write, first, last)` | `cpu.watch(write, first, last)` |
| Disarm and retrieve the last run's first hit | `board.watch()` | `cpu.end_watch()` |

Ranges are inclusive byte addresses. There is one monitor and one watch
per CPU. The monitor takes the minimum of SP at entry, SP on overlapping
guest writes and the first in-range byte of each write. This includes
predecrement saves before A7 updates. Restrict the range to the stack,
since unrelated writes in it also count.
It does not detect stack adjustments that never write. A watch finishes
the instruction before returning. A hit contains the aligned bus address,
data and byte-enable mask. No hit returns no Lua values or Python `None`.
Reads include instruction prefetch. Direct `memory` calls bypass taps and
may have MMIO side effects. Use `ram` and `display` for passive snapshots.

Install nanobind 2.9.2 in the build interpreter and use Python development
headers. With the pinned CPU available, build the optional module with

```sh
cmake -S . -B build/python -DALPHA_DESKTOP=OFF -DALPHA_PYTHON=ON \
  -Dnanobind_DIR="$(python3 -m nanobind --cmake_dir)" \
  -DPython_EXECUTABLE="$(command -v python3)" -DCMAKE_BUILD_TYPE=Release
cmake --build build/python -j2
ctest --test-dir build/python --output-on-failure
```

With the build directory on `PYTHONPATH`, `alpha_board.Neo(flash_bytes)`
creates an isolated machine from a prepared 2 or 4 MiB image. The initial
Python interface targets Neo. Python observer taps take the bus tuple
above. Use `clear_taps()` in a finally block to release callbacks before
discarding the CPU. Keep callbacks brief and avoid recursive execution.
The Python Neo-family instrumentation API is `alpha_board.Board(image,
"Neo")` or `alpha_board.Board(image, "Neo2")`. It checks the flash geometry against the
explicit model. The old `alpha_board.Neo(image)` entry point remains an
alias, with image-size inference only for callers that omit `model`.
