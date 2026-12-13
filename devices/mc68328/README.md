# DragonBall device regressions

Run the EZ328 chip-select regression with a MAME build that includes
`asma3k` and a ROM path containing its required ROMs:

```sh
python3 devices/mc68328/check-chip-select.py /path/to/mame /path/to/roms
```

The probe writes a word and then writes each byte lane separately through
the CPU program space. It checks the full value after each operation on
CSA, CSB, CSC, and CSD. MAME runs in a temporary directory with disposable
configuration and NVRAM.
