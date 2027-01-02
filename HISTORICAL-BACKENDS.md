# Retired backend baseline

MAME was a reference board emulator; Unicorn was an experimental CPU backend.
Use the [archived checkout](https://github.com/betawise/alphasmart-emu/tree/8bc05a3380b812abafecfe5ebb62d8c73776ea98)
for the retired adapters, build instructions, and test scripts.

## MAME

The last MAME revision verified in this baseline is
[`f66d2c0a54595f80c76873e74022635009a7e64e`](https://github.com/betawise/mame/commit/f66d2c0a54595f80c76873e74022635009a7e64e).
The AlphaSmart fork contains the STOP and Neo interrupt optimizations.

Validation used AlphaSmart Emulator
[`2f4d549f0a86816eb375c6fb53e781cbe500f89a`](https://github.com/betawise/alphasmart-emu/commit/2f4d549f0a86816eb375c6fb53e781cbe500f89a)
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

The experimental backend used the
[Unicorn 2.1.4 release](https://github.com/unicorn-engine/unicorn/tree/8028ec436f2d9376525352dd38ed9ed6b9f6be10).
See `native/benchmarks/unicorn.md` in the archived checkout for the adapter's
requirements and limitations. The backend-fix commit
[`3137e0d`](https://github.com/betawise/alphasmart-emu/commit/3137e0db93229eb238538b65756ee18fe09d8cb0)
records passing Unicorn CTests and Neo/AS3000 BetaWise ROM acceptance.
Unicorn was not rebuilt or retested in this baseline run.
