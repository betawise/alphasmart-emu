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


For shared-device changes, also run the stock Palm m100 and PLS1000
[compatibility replays](STOCK_REPLAY.md). They preserve the native input
sequences and generate explicit screen-review checklists; completion alone
is not UI acceptance. The guide records the m100 wake-probe limitation and
the validated PLS1000 Algebra cartridge/input scenario.
