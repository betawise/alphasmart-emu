# Alternative backend baseline

MAME was supported as a reference board emulator. Unicorn was an
experimental CPU backend sharing the native board implementation with Moira.
This records a reproducible baseline before the planned Moira-only cleanup;
it does not claim that cleanup has already happened.

## MAME

The last MAME revision verified in this baseline is
[`f66d2c0a54595f80c76873e74022635009a7e64e`](https://github.com/betawise/mame/commit/f66d2c0a54595f80c76873e74022635009a7e64e).
The commit was local and not yet pushed when recorded. Its checkout was
clean after committing the STOP and Neo interrupt optimizations.

Build the Neo and AS3000 drivers with:

```sh
make -j1 JOBS=1 SUBTARGET=mame \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
```

Validation used AlphaSmart Emulator
[`397cf31318b4d2e4a20407f525a859ea611d91ca`](https://github.com/betawise/alphasmart-emu/commit/397cf31318b4d2e4a20407f525a859ea611d91ca)
plus the Lua fixture `TMPDIR` fix committed with this document:

- Firmware-free `run.py` device, STOP, interrupt and USB tests passed.
- The native single-job build and all eight CTests passed.
- `native/check-restart.py` passed for Neo and AS3000: native installation
  and restart, followed by MAME reopening the same disposable storage and
  computing Calculator's `123 - 45 = 78`.

These are targeted baseline checks, not a full BetaWise integration gate
or exhaustive CPU/device validation. Private ROMs, Calculator packages and
the AS3000 LCD font remain external inputs; see [native validation](native/README.md#validation).

## Unicorn

The experimental backend used
[Unicorn 2.1.4](https://github.com/unicorn-engine/unicorn/tree/2.1.4).
The adapter and its fixes are preserved in
[`397cf31318b4d2e4a20407f525a859ea611d91ca`](https://github.com/betawise/alphasmart-emu/tree/397cf31318b4d2e4a20407f525a859ea611d91ca/native).
The [historical experiment notes](https://github.com/betawise/alphasmart-emu/blob/397cf31318b4d2e4a20407f525a859ea611d91ca/native/benchmarks/unicorn.md)
describe its requirements and limitations. The backend-fix commit
[`efe624c`](https://github.com/betawise/alphasmart-emu/commit/efe624c4f520da689ba0f6715778f14e45cfc368)
records passing Unicorn CTests and Neo/AS3000 BetaWise ROM acceptance.
Unicorn was not rebuilt or retested in this baseline run.
