# Moira browser validation

Local Chromium acceptance covers Neo and Neo2 with System 3.15, and 3000
with System 3.01. The original two-model results below used Neo2 hardware
under its former "Neo" label.
Use a separate localhost port for testing: the benchmark intentionally writes
disposable legacy sessions to that origin's IndexedDB. Never run it on an
origin containing a user's saved session. Firmware is selected through file
inputs, not placed in the HTTP document root.

## Three-model migration results

- Public IDs, bundle filenames and new browser keys are `Neo`, `Neo2` and
  `3000`. Original Neo is 2 MiB/ISP1161; Neo2 is 4 MiB/ISP1763. Both known
  Neo SmallROMs are accepted on either hardware profile.
- Chromium boots all three default bundles, launches Hello World, checks
  the exact `hello, world` glyphs and compares every canvas pixel against
  the board frame. All three save and reopen independently.
- Existing `asneo:moira-v1` and `asma3k:moira-v1` sessions reopen under
  Neo2 and 3000. The old lowercase `neo` and `asma3k` firmware caches are
  also found. Saving writes only canonical keys; SHA-256 checks confirm
  byte-for-byte unchanged legacy RAM/flash, with the separate Neo session
  unchanged during Neo2 migration.
- The original Neo browser also installs AlphaWord into an existing saved
  session through its firmware Manager. Browser `a`, then `b` input produces
  exactly `ab` plus the document terminator and verified glyphs; explicit
  save and cold reopen retain the document and cursor geometry.
- Node/WASM acceptance passes for all three models, including malformed
  RAM, invalid model IDs, wrong Neo capacity, and DebugTool installation
  into a saved AlphaWord session. Firmware-free tests check every historical
  storage alias and canonical precedence. The unversioned MAME fallback is
  unchanged and unit-tested; actual MAME migration was tested in the earlier
  two-model port described below, not rerun for this rename.

New storage uses `ID:moira-v1`. Reads try that first, then each historical
alias's Moira key and unversioned key. For Neo2, `asmaneo2` precedes `asneo`.
Legacy backups are read-only except for explicit Forget/Reset actions.
Neo2 holds both historical browser locks and 3000 retains its original
lock, so an older tab cannot write concurrently with a renamed-model tab.

Use [`tests/web/board-check.js`](tests/web/board-check.js) on a disposable
test origin for exact System 3.15/3.01 glyph, RAM/cursor and canvas checks.
Copy it into a uniquely named public scratch directory and import it from
the browser console/tool. `boardChecks(Module, ID)` exposes bounded `until`
for backend-only key stimuli and `untilBrowser` for actual browser input.
Do not synchronously advance guest time while a browser key's dwell is
pending: key release is serviced by the browser RAF loop.
Hello World's one-based source line 1 is bitmap row 0, column 16 on either
Neo and column 14 on 3000. Its menu item is row 2, column 4/2 respectively.
Keep firmware and private saved fixtures out of the HTTP document root.

## Functional results

- Both published BetaWise bundles boot to their expected applet menus.
  Neo's five complete packages were also matched byte-for-byte in flash.
- Hello World launches on both models. Expected text is specified by its
  source and checked using the firmware glyph tables, without image inference.
  Every canvas pixel matches the shared board frame, and the CSS display
  fills the screen area rather than remaining at native 1x size.
- AlphaWord accepts browser input on both models; typed documents survive
  explicit save and reopening. Backspace and explicit physical Shift key
  events also pass on Neo. The browser tool's chord action supplies modifier
  flags without a separate Shift key event, so it is not a physical-chord test.
- Actual MAME checkpoint output reopens in Moira on both models, including
  AS3000's native-word RAM byte order. SHA-256 comparisons confirm that saving
  the migrated session leaves both legacy RAM and flash unchanged.
- Startup applet installation into saved sessions preserves documents on
  both models. Native acceptance also covers a duplicate installation after
  another cold reopen, with exact before/after storage equality.
- In-browser visibility-event testing observes zero guest ticks while hidden,
  resumed execution afterward, and key release on blur/hide. Firmware-free
  tests independently cover bounded catch-up and short-keypress dwell.
- A missing bundle produces an error, releases the session lock and permits
  a successful retry. Damaged RAM geometry is rejected without replacing the
  legacy backup. An injected execution fault is reported and disables saving.

The added saved-session regression exposed a Neo USB handshake issue:
the restored and newly armed deadlines can have the same value. The installer
invalidates that field only in its disposable trial, then waits for a fresh
firmware write. Failed and duplicate installs leave the live session unchanged.

## Browser comparison

Both builds used Emscripten 6.0.13 and `-O2`. MAME was built from
`f66d2c0a54595f80c76873e74022635009a7e64e` with the browser patch;
Moira uses the pin recorded in `build-web.sh`.

One local sample per backend/model, not a statistical or cross-device claim:

| Model | Backend | Initialization | 31 guest seconds | Capacity | WASM memory |
| --- | --- | ---: | ---: | ---: | ---: |
| Neo2 | MAME | 218 ms | 18.850 s | 1.64x | 49.875 MiB |
| Neo2 | Moira | 25 ms | 3.822 s | 8.11x | 32 MiB |
| 3000 | MAME | 166 ms | 12.613 s | 2.46x | 34.625 MiB |
| 3000 | Moira | 17 ms | 2.038 s | 15.21x | 32 MiB |

Initialization uses a warm local HTTP/cache path and excludes guest boot.
WASM memory is the linear memory allocation, not browser RSS or total memory.
Neo2's optional Manager installation can grow that allocation to 46.125 MiB.
The interactive launcher remains real-time paced; these are uncapped tests.

Each run starts the same disposable AlphaWord document containing `ab`,
types 30 `c` characters at matching guest-time deadlines, renders at 60
frames per guest second, and verifies the complete resulting document plus
its terminator. MAME also verifies each preceding document in Lua. Its
Emscripten main loop is switched from RAF to immediate scheduling after the
first speed callback; `-nothrottle` alone still leaves it RAF-limited.
Moira uses one MessageChannel task per rendered frame. Thus this compares
browser implementations, including SDL versus direct canvas overhead,
not CPU cores in isolation.

| Payload | Backend | Raw bytes | gzip-9 bytes |
| --- | --- | ---: | ---: |
| JavaScript | MAME | 263,744 | 62,874 |
| JavaScript | Moira | 68,012 | 18,052 |
| WASM | MAME | 33,202,030 | 5,784,035 |
| WASM | Moira | 2,035,472 | 263,142 |

Gzip sizes use Python `gzip.compress(..., compresslevel=9, mtime=0)`.
They exclude common firmware, applets and frontend assets. WASM is about
22x smaller compressed; JavaScript plus WASM is about 21x smaller.

## Reproduce

Build the normal site with `build-web.sh`, and the comparison assets with
`build-web-mame.sh`, using one local build job. The latter publishes into
`native/build/mame-comparison-site/`, not the normal site.

Run the ordinary checks and optional saved-session startup installation:

```sh
node --test tests/web/*.test.mjs
ctest --test-dir native/build/board-tests --output-on-failure -j1
python3 -B native/check-models.py native/build/board-tests/acceptance \
  "$NEO2_FIRMWARE" "$EARLY_SMALLROM" "$AS3000_FIRMWARE" \
  --wasm native/build/web/alphasmartweb.js --startup-applet "$STARTUP_APPLET" --usb
```

`STARTUP_APPLET` must be a compatible package not already in the initial
AlphaWord-only flash; it is optional. These WASM checks run in Node.
Both firmware directories must include Calculator for native acceptance.
The early SmallROM is a separate private input, not selected from the model ID.

For each model, run `acceptance MODEL FIRMWARE --mame-fixture` in a new,
private disposable working directory. It creates `fixture/editor`, an ASM1
session containing `ab` and a registered Calculator. Do not serve this file
or any firmware directory.

Copy `tests/web/benchmark.html` into a uniquely named temporary directory
under `site/`, as `index.html`. Put the comparison MAME JavaScript and WASM
beside it in `mame/`. Serve `site/` on a separate port and first use its normal
launcher to cache each model's ROMs. In the benchmark select the model,
backend and private `fixture/editor` through the file input, confirm the
disposable-origin warning, and run. Alternatively select raw files named
`ram` and `flash`; AS3000 RAM must already be in MAME native-word order.

The harness writes MAME checkpoints under the old browser's legacy keys
and removes only the disposable origin's Moira key, allowing a subsequent
normal-launcher migration test. Current MAME's AS3000 device file is named
`flash_micron`; the old browser's stored field is `flash`.

Remove the temporary public harness, private fixtures and test-origin browser
storage afterward. Keep the ordinary site assets for local testing.
These results are emulator validation, not hardware testing or a full
BetaWise integration gate.
