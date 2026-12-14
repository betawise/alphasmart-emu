# Stock-firmware DragonBall compatibility replays

These tests belong here because AlphaSmart shares MAME's MC68328/EZ328 device
implementation with unrelated machines. A passing AlphaSmart USB or keyboard
test cannot establish that GPIO, interrupts, timers, chip selects, PLL or LCD
changes preserve those consumers. Palm m100 exercises EZ328 GPIO/ADC/stylus
and system startup; PLS1000 exercises the original MC68328, J/D keyboard wiring,
LCD and cartridge interface.

For changes to that shared device, rerun the relevant production-method tests,
native register probes, these stock-firmware replays on baseline and candidate
builds, and the AlphaSmart acceptance suites. Record which models, ROM hashes
and cases ran, what changed, and anything omitted. A changed CPU trace may be a
justified fix, as with m100 hardware-ID selection; matching blank screens or a
successful process exit never establishes boot or working input.

## Setup and running

Use Python 3 and Pillow. No OCR, model inference or network access is performed.
The private inputs and identities are documented in [palm/README.md](palm/README.md).
Supply uncompressed ROMs under `roms/palmm100/` and `roms/pls1000/` in your ROM
path. The runner checks exact sizes and SHA-1 identities before launching MAME.
ROMs, cartridges, executable builds and captures are not committed.

A reduced build containing both systems is sufficient:

```sh
make -C "$MAME_SOURCE_ROOT" -j2 REGENIE=1 SUBTARGET=gpiopalm \
  SOURCES=src/mame/palm/palm.cpp,src/mame/brainchild/pls1000.cpp \
  OPTIMIZE=1 NOWERROR=1
python3 devices/mc68328/stock-replay.py \
  --mame "$MAME_SOURCE_ROOT/gpiopalm" \
  --rompath devices/mc68328/palm/roms \
  --case m100-boot-input --case pls1000-boot \
  --output /tmp/dragonball-candidate
```

Use a new output directory for each run; existing directories are refused.
The emulator's working directory, default config/NVRAM and snapshots are all
inside that disposable run. `-noreadconfig` prevents inherited configuration.
Run the baseline binary into a separate output directory using the same cases.
Record source revisions and compare each stage's pixels and CPU/interrupt
metadata. Each `review.json` includes the exact command, input identities,
pixel hashes, native dimensions, trace values and an explicit review criterion.
`review.html` presents the screenshots beside those criteria.

The replay uses fixed screen-frame events for these exact ROMs, with bounded
host/guest deadlines. Only native ioport controls are changed; no guest RAM,
CPU register, firmware call or saved session is patched. This is a repeatable
scenario, not a general UI driver or a state-predicate acceptance engine.

## What a result means

The runner checks completion markers, all planned checkpoints, readable image
files, nonblank required screens and selected hardware state. PLS1000 BIOS
startup also requires its enabled LCD and cartridge-wait loop at PC `0x4064`.
Missing frames, Lua errors, unexpected exits and timeouts fail the run.

**Exit zero means capture/hardware assertions completed, not UI acceptance.**
Each screen still requires review against the authored criterion. The result
keeps `screen_review_required: true` and `review_passed: null`; it does not
convert blank or merely unchanged output into a passing user interaction.
Record the review verdict and a brief explanation separately, then discard
raw captures after summarizing. Without `--output`, diagnostics are temporary
and removed automatically; that mode alone cannot complete screen review.

The failed live-OCR experiment is not part of this suite. These manual-review
replays supplement the firmware-free and native register assertions; they are
not a replacement for them and are not added to firmware-free CI.

## Cases and known limits

| Case | Expected evidence | Current limit |
| --- | --- | --- |
| `m100-boot-input` | Welcome, three calibration targets, preferences, Setup complete, launcher, Date Book and its Details dialog | Physical application-button probes are replayed, but their presence is not accepted as proof of working hard keys. Review the launcher checkpoint explicitly. |
| `m100-wake` | Visible pre-sleep dialog, display off, and the application restored after Power | Baseline and GPIO-patched builds remain blank after wake. The runner returns nonzero for this known failure; it is not silently skipped or blessed. |
| `pls1000-boot` | Brainchild title and insert-cartridge prompt, LCD enabled and BIOS waiting for a cartridge | Early startup can remain black. Capture at 1800 frames; boot alone does not cover cartridge operation. |
| `pls1000-cart` | Cartridge startup, Menu, A, Page Right, B and Menu checkpoints, plus cartridge reads | Exploratory scenario pending a verified local cartridge and first screen review. Generic button presses alone are not an accepted lesson test. |

Run the known wake limitation explicitly when evaluating interrupt/power changes:

```sh
python3 devices/mc68328/stock-replay.py --mame /path/to/gpiopalm \
  --rompath devices/mc68328/palm/roms --case m100-wake \
  --output /tmp/dragonball-wake
```

## Cartridge coverage

Yes: add a real cartridge scenario before claiming PLS1000 application/input
coverage. A useful bounded test is **one identified cartridge, one lesson,
one answer with expected feedback, a page transition, and return to its menu**.
This covers much more of the J/D input and memory/LCD path than the BIOS prompt,
while remaining reproducible. It still does not establish that every cartridge
or feature works.

MAME's `hash/pls1000_cart.xml` lists five 256 KiB images. The replay recognizes
those exact SHA-1 identities (Algebra, Capitalization, Decimal Math, Punctuation,
Word Knowledge); an unknown or wrong-sized image is rejected. For example:

```sh
python3 devices/mc68328/stock-replay.py --mame /path/to/gpiopalm \
  --rompath devices/mc68328/palm/roms --case pls1000-cart \
  --cartridge /private/roms/cart_algebraintro_m27c2001.bin \
  --output /tmp/pls1000-algebra
```

No cartridge image is currently available locally, and this case has not been
executed or accepted. After obtaining one, verify its manifest hash, inspect
its startup/menu, replace or refine the generic input sequence to target a
specific lesson, and author explicit expected content/feedback for each stage.
Keep that fixture identity and expectation separate from any failing capture.

## Recorded validation, 2026-12-14

The runner was executed against the dedicated GPIO build `01f4c3d1a549`, a
matching build using upstream baseline `296d44749f3` CPU source, and the Palm
integration build `9fbb91bb266`. All ten m100 boot/input checkpoint pixel
buffers matched between baseline, candidate and integration. The two PLS1000
checkpoints matched between baseline and candidate. The early black PLS screen
was diagnostic; the later title/cartridge prompt was separately reviewed.

Review of the ten m100 screens confirmed the documented welcome/calibration,
preferences, setup completion, launcher, Date Book and Details dialog. Review
of the PLS1000 prompt confirmed stock BIOS startup. The baseline and candidate
`m100-wake` cases both returned nonzero for a blank wake screen. That result is
an unresolved existing limitation, not a passing wake assertion. The cartridge
case remains unexecuted because a verified cartridge image is not local.

The production emulator source was not changed for these replays. The final
runner's completion and hardware assertions were also exercised without retained
output, and its Python syntax and diff formatting were checked. Private ROMs,
raw captures, trace files and comparison hashes remain disposable diagnostics.
