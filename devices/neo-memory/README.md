# Neo low SRAM regression

Imported from the staged `asneo-emu` work. The production fix is already
in `betawise/mame` (`7316e2fb0cb`), now on `feature/usb`.
The [original investigation](R17_LOW_RAM_MMIO_20261118.md) records historical
sources, commands and results; its old checkout paths are not prerequisites.

From the workspace root, build both drivers and run:

```sh
make -C mame -j2 SUBTARGET=mame \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
work=$(mktemp -d)
SDL_VIDEODRIVER=dummy mame/mame asneo -rompath /path/to/private/roms \
  -video none -sound none -nothrottle -seconds_to_run 8 \
  -nvram_directory "$work/nvram" -cfg_directory "$work/cfg" \
  -autoboot_delay 0 \
  -autoboot_script mame-alphasmart-tests/devices/neo-memory/low-ram.lua
```

Require exit zero and `PASS low Fxxx SRAM`. The test samples original System 3
boot, checks independent low SRAM/high GPIO, and executes native CPU short/long
addressing instructions. It uses disposable RAM/flash and no screen inference.
