# Low SRAM and high peripheral decoding

## Evidence and change

Sources compared locally: asneo-emu dd9b312dafe3db9eb6adf9b000eda731753b86fe,
MAME overlay 53bcc26e4e5a6300a8742cffdc215290f3224a37, the existing reuse
matrix and boot/UART closure notes, and MAME's mc68328.cpp high EZ peripheral
map. No Dana source checkout was present locally. Prior AI-derived reverse
engineering repositories/SDK were excluded per this investigation's user
instructions. No remote job or synchronization was authorized or attempted.

| Subsystem | Previous behavior | Neo evidence | Minimal change | Risk / directed criterion |
|---|---|---|---|---|
| SRAM/VZ address decode | Every 0000F000–0000FFFF access was redirected into VZ registers | Original Neo2013 constructor uses 1504-byte dialog pool at 7E92; activation stores current pointers at F412/F416 and editor state at F43E. Existing mapping returned FFFFFFFF, causing an address error at 4346F8. | Remove the two low-address redirects in ram_r/ram_w; retain the complete FFFFF000–FFFFFFFF map and 32-bit CPU addressing. | Original SmallROM/main boot must still execute; high GPIO must remain usable; native absolute-short Fxxx must sign-extend to FFFFFxxx, while absolute-long 0000Fxxx reaches independent SRAM. |

The firmware's absolute-short Fxxx operands already sign-extend in the 68000
CPU core. They do not justify a low 64K peripheral mirror. No firmware service
or ROM byte is patched. Both the maintained overlay source and local MAME
working driver receive the same change.

## Reproduction

Build the existing single target, then run with original private ROM packages:

```sh
make -C mame -j1 SUBTARGET=neodiag SOURCES=src/mame/skeleton/alphasneo.cpp \
  NOWERROR=1 OPTIMIZE=0 PRECOMPILE=0 REGENIE=1
mame/neodiag asmaneo2 -rompath /path/to/roms -video none -sound none -nothrottle \
  -nvram_directory /tmp/neo-low-ram/nvram -cfg_directory /tmp/neo-low-ram/cfg \
  -autoboot_delay 0 -autoboot_script asneo-emu/tests/low-ram.lua -seconds_to_run 8
```

Use SDL_VIDEODRIVER=dummy on a headless host. The Lua regression checks sampled
entry into original System 3, independent low SRAM/high GPIO through Lua, and
actual CPU short/long operand decoding. Font-dialog syscall integration is
tracked separately in betawise/research/syscalls/dialog. Passing these checks
is not a new certification of every VZ address mode or hardware peripheral.

The local MAME checkout additionally requires the current screen configuration
API: `SCREEN(cfg,"screen").set_lcd()` replaces the removed `SCREEN_TYPE_LCD`
constructor argument. This is the equivalent LCD setting, not a display-model
change. Both copies of the driver receive it so the maintained source builds
against the checkout used for validation. The research build uses one compiler,
OPTIMIZE=0 and PRECOMPILE=0 to bound memory; NOWERROR=1 works around existing
GCC warnings in unrelated MAME code. Regenerating build files is required when
changing these options.

## Validation (2026-11-18)

The single-target build completed with the options above. Two zero-byte
memory-system object files left by interrupted builds initially caused link
errors; rebuilding those generated objects resolved the error without another
source change. The maintained low-ram.lua regression passes: original System 3
was sampled, low F412/F416 retain pointers, low F408 does not change high GPIO,
and native absolute-short/absolute-long writes reach their distinct targets.

On the resulting executable, the Betawise original-ROM suites pass 126
font-dialog cases, 50 wireless cases, 40 markup cases and 80 speech cases.
All eleven existing ABI groups pass (including both AS3000 and Neo fixtures;
the AS3000 executable was unchanged). These are directed regression results,
not certification of every device or radio path. Firmware images were not
modified. Both driver copies contain the same SRAM-decoding and screen-API changes.
Their pre-existing LCD/printer integration differences are retained; validation
used the local MAME working driver, not a rebuilt overlay checkout.

Research/build outputs were relocated from tmpfs into workspace disk storage
at .research-work/os3k-clean; /tmp/os3k-clean is a convenience symlink. The build
uses one compiler to keep memory bounded. Generated Doxygen output is discarded.
