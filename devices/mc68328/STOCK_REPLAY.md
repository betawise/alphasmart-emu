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

The m100 and cartridge-free BIOS replays retain fixed screen-frame events for
these exact ROMs. The Algebra case uses emulated-time deadlines and 1.1-second
key holds to span the BIOS one-second RTC keyboard poll. `inputs.tsv` records
press/release times, and `trace.tsv` records emulated seconds as well as display
callbacks; display frames are not an input clock. All cases have bounded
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
| `m100-wake` | Visible pre-sleep dialog, display off, and the application restored after Power | The legacy frame-based probe remains blank on both builds and returns nonzero. Its key holds need an emulated-time follow-up; this observation alone does not diagnose a driver defect. |
| `pls1000-boot` | Brainchild title and insert-cartridge prompt, LCD enabled and BIOS waiting for a cartridge | Early startup can remain black. Capture at 1800 frames; boot alone does not cover cartridge operation. |
| `pls1000-cart` | Algebra Equations/Inequalities Study: two answers, both feedback paths, page navigation, summary and mode-menu return | Validated only for the pinned Algebra image and first two Study questions. Other cartridges/modes and all 25 questions are outside this case. |

Run the known wake limitation explicitly when evaluating interrupt/power changes:

```sh
python3 devices/mc68328/stock-replay.py --mame /path/to/gpiopalm \
  --rompath devices/mc68328/palm/roms --case m100-wake \
  --output /tmp/dragonball-wake
```

## Algebra cartridge/input test

The verified fixture is **Introduction to Algebra (v2.83)**:

- MAME software list: `hash/pls1000_cart.xml`, software `algebra`.
- File: `cart_algebraintro_m27c2001.bin`, 262,144 bytes.
- CRC32: `bd8740ab`.
- SHA-1: `501ebde60a26ebd179564492c859b127472d9f5c`.
- Retrieved 2026-12-14 from the MAME 0.289 Software List ROMs (merged)
  collection linked by [Pleasuredome](https://pleasuredome.github.io/pleasuredome/mame/),
  infohash `8e4cfeac1d71387e8721d385a3d88fdc502bea2e`, selecting only
  `pls1000_cart/algebra.zip` (69,330 bytes). No bulk collection was downloaded.

The runner verifies size, CRC and SHA-1 against the supplied MAME manifest.
It stages a disposable software-list ROM package and loads
`pls1000_cart:algebra`. This matters: the generic slot's loose-file path reads
raw bytes into native 16-bit storage, so this little-endian host exposed the
header as `035a`; the software-list loader correctly exposes `5a03`. The
replay asserts that CPU-visible header and rejects the incorrect load path.
It does not edit or byte-swap the verified source image.

```sh
python3 devices/mc68328/stock-replay.py --mame /path/to/gpiopalm \
  --rompath devices/mc68328/palm/roms --case pls1000-cart \
  --hashpath /path/to/mame/hash \
  --cartridge /private/roms/cart_algebraintro_m27c2001.bin \
  --output /tmp/pls1000-algebra-candidate
```

`--hashpath` defaults to `hash/` beside the executable. Supply it explicitly
for a binary kept elsewhere, including the matching baseline build. Inputs
remain private: a retained cartridge run includes its temporary `roms/`
package as well as screenshots/logs; do not publish/archive that directory.
Discard it after recording the review. Tests do not download fixtures.

Only Algebra has a validated input profile. Other known manifest hashes are
recognized but rejected for this case until they have their own authored
sequence. The cartridge reports Review unavailable for this lesson, so the
case deliberately selects **Study**.

| Emulated seconds | Checkpoint / native input |
| --- | --- |
| 1.5 | Algebra title and publisher credits |
| 2.25 / 4.5 | A enters the lesson list; review A Equations/Inequalities through E Simplifying Expressions |
| 6.25 / 8.5 | A selects Equations/Inequalities; review its Study/Review/Test menu |
| 10.25 / 12.5 | A selects Study; question 1 asks for the relation between `16+21+2` and `30+5+4` |
| 14.25 / 16.5 | B (`=`) is correct because both sides equal 39; review correct feedback, 1/25 |
| 18.25 / 20.5 | Page Right advances to question 2: `30 / [box] = 18 / 3` |
| 22.25 / 24.5 | B (15) is deliberately wrong; E (5) is correct. Review incorrect feedback, 2/25 |
| 26.25 / 28.5 | Menu opens Study Menu: 25 questions, 23 unanswered, score 4% |
| 30.25 / 32.5 | D returns to the original Equations/Inequalities mode menu |

Each press lasts 1.1 emulated seconds. The runner verifies all eight complete
press/release pairs and their duration, all nine nonblank checkpoints, a
visible change between consecutive checkpoints, and exact restoration of the
mode-menu pixels. It samples 4,096 firmware cartridge reads, then removes the
read tap to avoid unnecessary observer overhead; this is a capped startup
sample, not a total traffic count. CPU/IRQ/LCD state is captured separately.
The cartridge case uses frame skipping for rendering, a 40-second guest limit
and a 240-second host deadline; scheduling is independent of display frames.
These assertions supplement the required screen-content review.

This is a bounded cartridge/input test, not exhaustive PLS1000 certification:
it does not finish all 25 questions, cover other lessons/cartridges/modes, or
establish physical hardware behavior. The older m100 hard-key/wake observations
also remain results of their specific frame-based probe; the PLS timing issue
shows why a timed follow-up is needed before inferring a device defect there.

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
an unresolved result of that legacy probe, not a passing wake assertion or a
confirmed driver defect. The cartridge case was subsequently executed as
recorded below.

The production emulator source was not changed for these replays. The final
runner's completion and hardware assertions were also exercised without retained
output, and its Python syntax and diff formatting were checked. Private ROMs,
raw captures, trace files and comparison hashes remain disposable diagnostics.


## Cartridge validation, 2026-12-14

The pinned Algebra image matched MAME's size, CRC and SHA-1. Baseline and
candidate completed the nine-checkpoint Study case with no replay assertion
failures. Every raw pixel checkpoint, sampled PC/SR/IMR/ISR/IPR/LCD value,
and native input-event timestamp matched exactly. Local review confirmed
both questions, correct and incorrect B feedback, the 23-unanswered/4% summary,
and return to the mode menu. Those expectations follow the displayed question
math and UI, not a reference image generated from a failed run.

The candidate is `fix/mc68328-gpio` at `01f4c3d1a549`. The matching baseline
uses upstream `296d44749f3` MC68328 source with the same driver/core build.
A negative control using loose raw-file loading was rejected for header
`035a`, with no replay-complete marker. The production emulator source was
unchanged: the loading, timing and validation fixes are in this replay.
Private images and raw runs are not committed; review results are summarized
here so captures can be discarded. Required BetaWise validation is recorded
with the commit, separately from the bounded private-ROM cartridge case.
