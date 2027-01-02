# AlphaSmart Emulator

The [native AlphaSmart Emulator](native/README.md) runs the AlphaSmart Neo,
Neo2 and 3000 using Dirk W. Hoffmann’s [Moira 68k CPU core](https://github.com/dirkwhoffmann/Moira).
It provides a wxWidgets desktop application and the default headless runner
for BetaWise. The browser uses the same Moira-based board implementation.
Applet feature tests live in BetaWise.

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
See [browser validation](WEB-VALIDATION.md) for local browser results
and the disposable-session test procedure.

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
`OS3KROM.OS3KOS` and `SMALLOS3KROM.OS3KOS` used by the emulator, along with
SmartApplets including AlphaWord Plus. Its InstallShield cabinets differ
from the Microsoft cabinet used by Neo Manager 3.9.3. For AS3000, unzip
the installer and use a tool such as `unshield` with `data1.cab` and its
companion files in the same directory. Select the ROMs from the
`SmartApplets` output directory. Supply `ks0066_f05.bin` separately from
the MAME ROM set.

## Development and validation

See the [native build and test instructions](native/README.md). The native
CTest suite and the JavaScript frontend tests run without firmware. The
[ISP1161 updater fixture](tests/usb/isp1161.md), UART and AS3000 GPIO fixtures
exercise the Lua board runner with local firmware. Use disposable storage
and exact local screen or guest-state assertions. Do not commit private
firmware, sessions or test artifacts.

## Licensing and provenance

The first-party emulator, browser launcher, and tools are
[GPL-3.0-or-later](LICENSE). Tests marked BSD-3-Clause
use the [Alpaxo Systems BSD notice](tests/usb/LICENSE).
See the [licensing overview](LICENSING.md) for the third-party notices.

## Retired backends

Moira is the supported emulator. MAME and Unicorn are retired; see the
[historical notes](HISTORICAL-BACKENDS.md) for their source and test results.
Existing MAME-format data and model aliases are still supported.
