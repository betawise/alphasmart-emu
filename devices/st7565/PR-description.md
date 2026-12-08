Historical LCD PR draft; validation results below describe the original run.
For current coverage and commands, see [README.md](README.md).

Title: Add a reusable ST7565R LCD device and use it for the AlphaSmart Neo

Replace the Neo driver's header-only two-controller LCD model with a normal MAME device in src/devices/video/st7565.{h,cpp}. Each device models one ST7565R parallel interface; the Neo driver owns the two-controller panel wiring. The device is included through scripts/src/video.lua like other display controllers.

The ROM's F8 booster-ratio and 81 electronic-volume sequences match this command family. Teardown photos show a Data Image module with epoxy-covered dies, so the Neo driver explicitly marks the ST7565R identification as provisional rather than claiming a verified part marking.

The model has bounded 132-column display RAM, a one-bit icon page, buffered/dummy reads, RMW/END addressing, side-effect-free debugger reads, active-low display status, distinct hardware/software reset behavior that preserves RAM, command parameter decoding, segment/common reversal, scrolling, inverse/all-points display, power-save blanking, and registered save-state data.

Remaining limitations are documented in the device: serial/pin-level bus interface, busy/reset-recovery timing, static-indicator waveform, and analogue voltage/contrast rendering. The implementation retains configuration registers without inventing unsupported analogue timing or brightness effects.

Validation:
- Rebuilt neodiag (release64) using the new video-device dependency.
- External validation passed: from the MAME directory, run `python3 ../mame-alphasmart-tests/devices/st7565/st7565test.py --mame ./mame --rompath /path/to/roms` with the separately supplied validation scripts.
- Parallel-bus suite: 64 checks through real MAME devices, including debugger reads, pending-command/latch save-state restoration, reset/RAM preservation, geometry and rendering modes.
- Firmware suite: full 264x64 drawing/capture, both controller boundaries, reusable pixel-exact screen save/restore, and all seven raster operations.
- git diff --check passed.

Validation scripts are kept outside the MAME repository and can be provided with the PR as reproduction artifacts. No new test target, regression files, or test-framework changes are included in the final PR diff. Validation requires user-supplied Neo ROMs. No ROM images or third-party emulator implementation code are included.

Reference: Sitronix ST7565R v1.3, 2005-11-25:
https://focuslcds.com/wp-content/uploads/Drivers/ST7565R.pdf
