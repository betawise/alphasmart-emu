# AlphaSmart Emulator

The [native AlphaSmart Emulator](native/README.md) runs the AlphaSmart Neo,
Neo2 and 3000 using Dirk W. Hoffmann’s [Moira 68k CPU core](https://github.com/dirkwhoffmann/Moira).
It provides a wxWidgets desktop application and the default headless runner
for BetaWise. The browser uses the same Moira-based board implementation.
MAME remains available for reference comparisons. Applet feature tests live in BetaWise.

See the [alternative backend baseline](HISTORICAL-BACKENDS.md) for the
verified MAME revision and historical experimental Unicorn dependency.
The [original Neo audit](NEO-PARITY.md) records model coverage and the
remaining work toward three-model parity.

The public model IDs are `Neo` (2 MiB, ISP1161), `Neo2` (4 MiB, ISP1763)
and `3000` (1 MiB). SmallROM is a separate firmware input: its revision
determines the native applet ceiling together with flash capacity, not the
model name. Both known Neo SmallROMs can be selected on either Neo model;
USB use requires firmware with a driver compatible with the selected chip.

On Neo and Neo2, connect the virtual USB printer, open the document in
AlphaWord, and press **Print** (F14 or **Press Print key**). In the desktop
app, the controls are in **Device**. In the browser they are below the
display. Use **Save USB printout** or **Download USB printout** to export
the captured printer-language bytes as a `.prn` file. The export includes
all jobs collected in the current emulator instance. Export before closing
the desktop session or reloading the browser; printouts are separate from
the saved device RAM and flash.

## Browser build

The launcher compiles the native board implementation and pinned Moira core
(`a029fe02f748ada12db04375f336a6c195825e0f`) to WebAssembly. The build prints
raw and gzip sizes for its JavaScript and WASM outputs. No MAME checkout,
SDL port, or firmware download is needed to build it.

Activate Emscripten 6.0.13,
then run from this repository:

```sh
JOBS=1 bash build-web.sh
python3 -m http.server --bind 127.0.0.1 --directory site 8000
```

Set `MOIRA_SOURCE=/absolute/path/to/Moira` to reuse the matching pinned
source instead of fetching it. Build and serve `site/` for a browser test
or a Pages deployment. For read-only SDK installations, use a writable
Emscripten `EM_CACHE`. License notices are copied beside the launcher.

Open <http://localhost:8000/>. For Neo, select the original Neo Manager
3.9.3 US Windows ZIP or its `Data1.cab`, then click **Start**. The page
extracts and verifies the two System 3.15 ROM packages locally. The
Windows `setup.exe` requires its companion cabinet. For a Mac DMG or
an already extracted installation, supply the two loose Neo ROM files.
AS3000 takes its own ROM packages and the `ks0066_f05.bin` LCD ROM. The optional SmartApplet picker works with either driver. You can also
supply a 4 MiB Neo flash image for a temporary session.

**Remember firmware on this browser** saves verified ROMs in IndexedDB.
Emulated RAM and flash are saved separately for each model when the tab
is hidden or closed. **Save session** confirms that a checkpoint completed,
and **New session** saves before returning to setup. The next launch of that model
restores its saved RAM and flash. Use **Reset saved session** under
**Startup options** to delete that model’s saved RAM and flash. The next
launch boots from the firmware and saves a new session. Remembered ROMs
are kept.

Previous MAME and pre-rename Moira browser sessions are imported without
overwriting the original IndexedDB records. Old `asmaneo2` and `asneo`
sessions map to `Neo2`. New checkpoints use canonical model IDs.
Explicitly resetting a model removes all its saved copies. Sessions contain
battery-backed RAM and flash, not live CPU state; reopening boots firmware.
The speed indicator reports unthrottled capacity (guest seconds per host
execution/rendering second), while interactive execution is paced to real
time and pauses in hidden tabs. This is not MAME's speed-percent metric.

Firmware-free frontend checks and private-ROM WASM acceptance:

```sh
node --test tests/web/*.test.mjs
node native/check-web.cjs native/build/web/alphasmartweb.js Neo /private/neo
node native/check-web.cjs native/build/web/alphasmartweb.js Neo2 /private/neo2
node native/check-web.cjs native/build/web/alphasmartweb.js 3000 /private/as3000
```

The acceptance check boots the battery dialogs, types into AlphaWord,
reopens battery-backed storage and rejects damaged session geometry.
Provide `alphawordplus.os3kapp` alongside each model's ROMs; AS3000 also
needs its LCD font. This test runs WASM in Node, not a browser UI.
See [browser validation](WEB-VALIDATION.md) for local browser results,
MAME comparisons and the disposable-session benchmark procedure.

Fresh sessions start with DebugTool, Hello World, and MicroPython
Extra from [BetaWise v0.3](https://github.com/betawise/betawise/releases/tag/v0.3).
Both Neos also get UCBLogo and the standard Neo terminal font. A user-supplied
applet takes precedence. Local builds download and verify that release by
default; set `BETAWISE_APPLETS_ZIP` to reuse a local copy. Applet source, including pinned
upstream dependencies, is available at the [BetaWise release source
tree](https://github.com/betawise/betawise/tree/v0.3).

### GitHub Pages

Set **Settings → Pages → Source** to **GitHub Actions**. Once the workflow
is on `master`, run **Publish emulator** from the Actions tab for the first
deployment. Later changes are picked up by the nightly check, or you can
run **Publish emulator** again to deploy immediately.

The nightly check runs at 09:23 UTC and skips the WASM build when the live
`build-revisions.txt` matches both the pinned Moira SHA and a hash of the
web/native build inputs. The deployed revision file lists the Moira commit on the
first line and the web input hash on the second. The manual trigger always
builds. Native source changes also invalidate the deployed build.

### Firmware downloads

The community has linked Internet Archive items for
[Neo Manager 3.9.3 US Windows](https://archive.org/details/neomanager-3-9-3-uspc-1)
and [AlphaSmart Manager 2.3](https://archive.org/details/asm-3000-manager-2.3-full-1).
The launcher links to the download page for the selected model. Download
the installer separately and choose the local file or files on the page.

The local `ASM 3000 Manager 2.3 Full.zip` contains the exact AS3000
`OS3KROM.OS3KOS` and `SMALLOS3KROM.OS3KOS` expected by MAME, along with
SmartApplets including AlphaWord Plus. Its InstallShield cabinets differ
from the Microsoft cabinet used by Neo Manager 3.9.3. For AS3000, unzip
the installer and use a tool such as `unshield` with `data1.cab` and its
companion files in the same directory. Select the ROMs from the
`SmartApplets` output directory. Supply `ks0066_f05.bin` separately from
the MAME ROM set.

## Requirements

- Python 3.11+ and a C++17 compiler (`c++`).
- A MAME source checkout containing the AlphaSmart changes under test.
- For LCD/Palm integration tests: suitable MAME builds and your own ROMs.
- Pillow for the optional Palm comparison (`python3 -m pip install Pillow`).

Set the source checkout explicitly; tests read its actual implementation rather
than a copied implementation bundled here:

```bash
export MAME_SOURCE_ROOT=/absolute/path/to/mame
python3 run.py
```

The default runs the firmware-free checks below. USB/IP tests open loopback
sockets and need local socket permissions. A missing implementation is a failure,
not a silently skipped test. Use a source revision with both the interrupt fix
and USB support; the initial USB baseline was `6a7b11dffbd` in
[isotherm/mame](https://github.com/isotherm/mame/tree/alphasmart).
The import validation section below records the component-test baseline.

## Combined emulator build

The workspace uses the `alphasmart` branch in `mame/` for both models:

```sh
make -C "$MAME_SOURCE_ROOT" -j2 SUBTARGET=mame \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
```

The emulator runners use the sibling `mame/mame` directly for both `asmaneo2`
and `asma3k`. No separate checkout, executable name or `PATH` search is needed.

## Shared DragonBall compatibility

Changes to the MC68328/EZ328 device also affect Palm and Brainchild systems.
Run the [stock-firmware replays](devices/mc68328/STOCK_REPLAY.md) alongside
component/native-register tests and AlphaSmart acceptance. The replays keep
ROMs private, use disposable machines, and distinguish completed captures
from reviewed UI behavior. Known hard-key/wake limitations and cartridge
coverage are recorded explicitly.

## Firmware-free tests

| Suite | What it exercises |
|---|---|
| `devices/mc68328/test_mc68328_interrupts.py` | Compiles the production interrupt-update methods into a small CPU-line fixture; checks ISR/IPR visibility, repeated masking/unmasking, and shared interrupt levels. |
| `devices/mc68328/test_mc68328_gpio.py` | Exercises MC68328/EZ328 A–G/J/K/M GPIO drive and pin-readback behavior; see [USB/GPIO review](devices/mc68328/GPIO_REVIEW.md). |
| [ISP1161 tests](tests/usb/isp1161.md) | Exercises the device port and documents optional 2005 SmallROM loopback checks. |
| `tests/usb/pdiusbd11.cpp` | Includes the production D11 header and drives I2C pins, endpoint buffers/status, SETUP, interrupts, and reset. |
| `tests/usb/test_usbip.py` | Imports the production Python bridge and checks USB/IP discovery/import, transfers, unlink, and cancellation synchronization through loopback sockets with a simulated firmware peer. |

Run them individually from this repository root:

```bash
python3 -m unittest discover -s devices/mc68328 -p 'test_*.py' -v
c++ -std=c++17 -Wall -Wextra -Werror \
  -I "$MAME_SOURCE_ROOT/src/mame/skeleton" tests/usb/pdiusbd11.cpp \
  -o /tmp/pdiusbd11-test
/tmp/pdiusbd11-test
python3 -m unittest discover -s tests/usb -p 'test_*.py' -v
```

These are bounded component tests. They do not prove full SoC correctness,
firmware enumeration, Linux VHCI attachment, or physical hardware behavior.

## ST7565R / Neo LCD integration

Build a MAME checkout with the ST7565R device and `asmaneo2` driver:

```bash
make -C "$MAME_SOURCE_ROOT" -j2 SUBTARGET=mame \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
python3 devices/st7565/st7565test.py \
  --rompath /absolute/path/to/private/roms \
  --output /tmp/st7565-run-001
```

The ROM directory must contain the `asmaneo2` files expected by that build.
The firmware suite was qualified with the July 2013 Neo system ROM. It uses
native firmware LCD operations, not Betawise applets. The parallel-bus suite
checks device handlers, reset, RAM boundaries, command parameters, save states,
and rendering. The firmware suite checks exact pixel/raster results and
save/restore. Both run with disposable configuration/NVRAM. Commands and logs are retained in
the printed output directory (a new temporary directory unless `--output` is set). See
[the LCD notes](devices/st7565/README.md).

Supply `--control-panel /path/to/ControlPanel.OS3KApp` to also run the original
vendor LCD RAM diagnostic with independent RAM assertions and two fault-injection
controls. See [Control Panel diagnostics](devices/st7565/control-panel.md) for
the required image hash, standalone command, and hardware coverage limits.

The LCD runner also executes the [Neo low SRAM regression](devices/neo-memory/README.md),
covering independent low RAM/high GPIO and native CPU short/long addressing.

## Palm interrupt compatibility comparison

The optional before/after regression exercises other DragonBall machines to
check that the interrupt change does not alter their sampled behavior. Supply
both builds and private ROMs as described in
[the Palm instructions](devices/mc68328/palm/README.md), then run:

```bash
python3 devices/mc68328/palm/compare.py
```

It compares exact pixel buffers and CPU/interrupt traces; matching screens are
bounded compatibility evidence, not proof of full machine functionality.

## Contribution and artifact policy

Keep tests focused on MAME hardware/device behavior. Coordinate Betawise feature
coverage in its own repository. A new test should state the MAME revision,
required ROM identity (hash, not ROM bytes), command, expected result, and limits.
Use fresh/disposable RAM, flash, and configuration; never a user's saved session.
Neo validation must use deterministic local pixels/RAM, never model inference.
Do not generate expected images from a failing capture.

Keep local run logs, raw records, hashes, and assertion results outside Git; share
reviewable summaries and reproduction steps. Generated artifacts, private ROMs,
and executables are ignored. Review new fixtures for provenance and licensing.

## Licensing and provenance

The first-party emulator, browser launcher, and tools are
[GPL-3.0-or-later](LICENSE). Tests marked BSD-3-Clause
use the [Alpaxo Systems BSD notice](tests/usb/LICENSE).
See the [licensing overview](LICENSING.md) for the third-party notices.

Repository extraction and documentation were assisted by Codex (GPT-6).

## Import validation (2026-11-20)

Against MAME source `6a7b11dffbd`: interrupt fixture, D11 C++ suite, and both
USB/IP unittest cases passed. Python sources compile and all three Lua scripts
parse with MAME's bundled Lua. LCD and Palm firmware integration runs were not
repeated during extraction; their accompanying notes describe historical runs.
