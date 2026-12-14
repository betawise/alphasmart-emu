# External DragonBall compatibility smoke test

The MAME interrupt change was compared against its parent implementation using
the same combined `asma3k`/Palm build. Only `mc68328.cpp` was replaced for the
baseline build, then the fixed source and normal binary were restored.
No test instrumentation was added to MAME source.

## Firmware

Images are publicly accessible at https://palmdb.net/app/palm-roms-complete .
These are third-party firmware downloads, not entries in MAME's officially
licensed free-ROM collection. ROMs are local test inputs and are not committed
or redistributed with the change. The historical private provenance record documented preparation and hashes.
Expected ROM SHA-1 values for reproduction are:

- `palmiii`, Palm OS 3.3 English, MC68328:
  SHA1 `e4626f1d33eca8368284d906b2152dcd28b71bbd`.
  The downloaded image omits its zero-filled tail; pad to 2 MiB.
- `palmiiic`, Palm OS 4.0 English, MC68EZ328:
  SHA1 `54321dcaedcc80de57a819cfd599d8d1b2e26eeb`.
- `palmm100`, Palm OS 3.5.1 English, MC68EZ328:
  SHA1 `c46248d6f05cb2f4337985610cedfbdc12ac47cf`.

## Executed coverage and results

Each binary ran each machine from fresh state for 1200 screen frames. Normal
input events pressed/released the pen at (80,80), Button 1 and Power twice.
Nine checkpoints per machine captured raw screen pixels, PNGs, PC, SR, IMR,
ISR and IPR. No guest firmware, registers or RAM were patched by the replay.
All 27 screen checkpoints were byte-identical between before and after; all
three sampled CPU/interrupt traces were identical. All six runs exited normally.
The external interrupt fixture separately fails with the pre-fix methods and
passes with the fixed methods.

This is bounded before/after compatibility coverage, not proof of complete
Palm functionality, successful navigation through every first-boot prompt,
or comprehensive wake/sleep correctness. In particular some later m100
captures are blank in both versions; matching blank frames are not counted
as proof of successful wake. Earlier nonblank screens are preserved as well.
No model/vision inference was used: pixel buffers and trace bytes were compared
directly. A full MAME build and DEBUG=1 build have not been run for this change.

## Reproduction

Historical run logs, binaries, provenance files, and captures were not imported
into this repository. Supply builds named `mame-before` and `mame-after` beside
`compare.py`, each containing the three Palm drivers above. Put your own ROMs
under `roms/<machine>/` beside the script, with MAME's expected filenames. Record
both build commits and firmware hashes alongside your results.

Run `python3 devices/mc68328/palm/compare.py` from the repository root. It creates
`runs/` beside the script and refuses to overwrite an existing run directory.
Move previous results aside before rerunning. Logs, commands, raw pixel buffers,
PNGs and traces are retained there, and `comparison.json` records the results.
The runner fails on missing/different checkpoints, trace mismatch, nonzero exit,
or timeout. These generated files and local binaries/ROMs are ignored by Git.

The sibling firmware-free fixture runs with:

```bash
MAME_SOURCE_ROOT=/path/to/mame python3 -m unittest discover \
  -s devices/mc68328 -p test_mc68328_interrupts.py -v
```


## Stock boot/input investigation, 2026-12-14

Fresh stock Palm m100 3.5.1 machines were exercised through welcome, stylus
calibration, preferences and setup completion. Native stylus input reached the
application launcher, opened Date Book, and invoked its Details dialog. These
were observed screens, not merely matching blank frames or successful process
exits. Matching upstream-baseline and GPIO-patched runs reached the same
application/dialog screens. No guest registers, firmware or RAM were patched.

The reproducible native input sequence uses screen frames: tap (80,80) at
350 and 450; calibration targets (10,10) at 550, (150,150) at 650 and (80,60)
at 750; Next (64,153) at 850; Done (128,153) at 950; Date Book (24,65) at 1500;
Details (95,153) at 1700. Hold each pen press for ten frames, then release.
Capture setup completion at 900, launcher at 1400, Date Book at 1600 and its
dialog at 1800. Use the ROM identities above, disposable RAM/configuration,
`-noreadconfig`, and a reduced Palm build. These fixed-ROM procedures are
manual observations, not a new automated acceptance suite.

The physical Date Book button did not open its application in the baseline
probe. Power-off followed by another Power press left a blank display in both
matching baseline and patched runs. Full hardware-key and sleep/wake operation
is therefore not established; do not describe the m100 as fully functional.
An attempted live local-OCR automation encountered host timeouts, recognition
errors and an interrupted emulator run; it was not accepted as passing test
coverage and was not retained as a regression test.

The PLS1000 BIOS was found at
[Planet Emulation](https://www.planetemu.net/en/rom/mame-roms-merged/pls1000).
`at27c512r.u2` is 65,536 bytes with SHA-1
`7118108bd491434934910df072842d46a9ea6223`, matching MAME's driver. It is an
ignored local input under `roms/pls1000/`, not redistributed here.

Stock PLS1000 boots to the Brainchild title and “then insert a cartridge”
prompt. A longer run was necessary: early 600-frame captures were black;
1800-frame captures showed the prompt in both builds and were pixel-identical.
The BIOS reached its cartridge-wait STOP loop at PC 0x4064 with LCD enabled.
No cartridge was supplied, so this proves the cartridge-free BIOS startup,
not cartridge/application operation. Run a reduced target containing
`src/mame/brainchild/pls1000.cpp`, fresh disposable NVRAM, `-noreadconfig`,
and capture after 1800 frames. The existing synthetic-ROM GPIO test remains
separate from this stock-BIOS observation.


These native sequences are now saved in the reusable
[stock replay runner](../STOCK_REPLAY.md), including a separate wake-failure
probe and a hash-checked cartridge replay entry point. The generated review
report preserves explicit expected screens without the unreliable OCR harness.


The subsequent [Algebra cartridge test](../STOCK_REPLAY.md#algebra-cartridgeinput-test)
now covers a verified software-list image, two Study answers with opposite
feedback, page navigation, scoring and menu return on baseline/candidate.
The legacy frame-based m100 hard-key/wake observations above have not been
revalidated with RTC-spanning key holds, so they do not independently establish
a hardware-driver defect.
