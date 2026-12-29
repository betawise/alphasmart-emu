# AlphaWord timing experiments

The patches and measurements below describe the original experiments
before the production changes. Do not apply them to current sources.
The current MAME driver tracks aggregate IRQ levels per machine and
forces synchronization on reset. Its generated 68000 STOP handlers skip
idle polls in full direct and indirect execution only. MCU handlers with
internal event deadlines, 68008 handlers and partial handlers are unchanged.
The standalone core now batches idle polls on both models.

To test the edited MAME sources, set `MAME_SOURCE_ROOT` to the checkout
and run `python3 -B -m unittest test_mc68328_interrupts test_vz_interrupts test_m68000_stop`
in [the device test directory](../../devices/mc68328). The fixtures compile
the production methods with controlled line and scheduler inputs.

## Neo startup cost

The earlier 69.8× and 37.04× runs started from different firmware states.
The latter replayed the first restart after installation on every trial.
To isolate startup, the current board code was built twice with GCC 12.2
and tested with [three disposable sessions](../README.md#headless-speed-comparison).
The two Calculator sessions had byte-identical flash. All three contained
`ab` in File 1. Each run included startup and verified all 30 keystrokes.

Medians of seven runs per cell, reversing the order each round, with
the test suite and USB/IP guests stopped. CPU time was within 1 ms of
wall time at each median.

| Neo 3.15 startup | RAM at 0x35f8 | -O2 wall | -O2 speed | -O3 wall | -O3 speed |
| --- | --- | ---: | ---: | ---: | ---: |
| Before installation | 0x2675 | 0.359 s | 83.6× | 0.360 s | 83.4× |
| First restart after installation | 0x0000 | 0.595 s | 50.4× | 0.562 s | 53.4× |
| Back in AlphaWord with Calculator installed | 0x2675 | 0.365 s | 82.3× | 0.357 s | 84.0× |

On the first restart, System checks the directory marker at PC `0x41744c`.
With the marker cleared it rebuilds the directory and polls the RTC at
`0x4176f8` and `0x4178e4`. This path took 98,063 crystal ticks (2.99 guest
seconds). A separate instrumented run counted 19.36 million active CPU
steps versus 11.13 million on the following restart. After the first
eight guest seconds both ran about 3.39 million active steps. The loops
execute instructions, so the STOP optimization cannot skip them.

The one-time startup explains a large part of the earlier gap. The
compiler setting had a much smaller effect. Historical host conditions
were uncontrolled, so the remaining difference cannot be assigned to
a specific code change. Keep the first restart for installation tests
and use the editor session for routine speed comparisons.

## Standalone board rewrite

With the MIT board models, the Release build (GCC 12, `-O3`) and
the local optimized MAME build based on `afe1db66d7d` accepted all 30 keypresses on each
run. These runs started from disposable sessions with Calculator
installed and AlphaWord active. Medians include startup.

| Model | MAME wall | MAME speed | AlphaSmart Emulator wall | AlphaSmart Emulator speed |
| --- | ---: | ---: | ---: | ---: |
| Neo 2 | 3.09 s | 9.71× | 0.81 s | 37.04× |
| AS3000 | 1.84 s | 16.30× | 0.24 s | 125.00× |

The older measurements below used different compiler flags, workloads
and host load. They do not isolate the effect of replacing the devices.

## Before the board rewrite

On 2026-12-28 the rebuilt workspace binaries gave these median results
over three 30-second AlphaWord typing runs, including process startup.
Both emulators checked all 30 keystrokes in document RAM on every run.

| Model | MAME wall | MAME speed | AlphaSmart Emulator wall | AlphaSmart Emulator speed |
| --- | ---: | ---: | ---: | ---: |
| Neo 2 | 2.66 s | 11.3× | 0.43 s | 69.8× |
| AS3000 | 2.23 s | 13.5× | 0.20 s | 150× |

Host load and build flags differ across runs. These are headless speeds
for a workload with long idle periods. Comparing the two rows with the
historical measurements below cannot isolate individual changes. Both
Neo display comparisons passed exact controller RAM and flag checks.

## Historical experiments

Use disposable source copies and the [typing benchmark](../README.md#headless-speed-comparison)
with the same saved session for each model. Apply MAME patches with
`git apply` from the MAME root. Rebuild each variant in a separate copy.
The native STOP patch records an earlier experiment. It predates the
[shared idle scheduler](../README.md#architecture) and no longer applies.

On this Debian laptop the wxWidgets Release build with GCC 12.2,
`-O2 -DNDEBUG` and four jobs took 2m11s including configuration.
The executable was 6.03 MiB, or 5.09 MiB stripped. The two-machine
MAME build at afe1db66d7d took about 47 minutes of elapsed build time
excluding deliberate pauses, including one interrupted build resumed
incrementally. The executable was 67.60 MiB, or 47.91 MiB stripped.
The builds used different flags and job counts due to memory pressure.
Neither size includes shared libraries, firmware or sessions.

```sh
make -j2 SUBTARGET=mame SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp OPTIMIZE=1 NOWERROR=1
```

## What changed

* [MAME STOP](../../patches/benchmarks/mame-stop.patch) runs the normal 68000 STOP handler once,
  then skips repeated four-cycle polls to the end of the scheduler slice
  when no exception is pending. It affects the shared CPU. Interrupt
  boundaries, tracing, debugger behavior and other machines need testing.
* [Neo IRQ](../../patches/benchmarks/mame-irq.patch) suppresses unchanged input levels. The driver
  otherwise submits six levels at every 32,768 Hz tick. The experimental
  static cache cannot handle multiple machines, reset or state restoration
  reliably. A production cache would need per-device state and resynchronization.
* [Neo LCD](../../patches/benchmarks/mame-lcd.patch) disables bitmap drawing for cost measurement.
  Controller writes still run. This produces no usable display.
* [Native AS3000 STOP](alphasmart-as3000-stop.patch) advances through idle time
  to the next timer or crystal edge, respecting two-cycle granularity.
  The typing and Calculator checks passed. USB, wake-up timing and peripheral
  edge cases still need coverage. Neo already skips eligible idle periods.

## Measurements

The table uses median whole-process wall time over three interleaved runs
of 30 guest seconds. Each run checked all 30 typed characters in SRAM.
Host load varied considerably. Compare within this series only.

| Model | Variant | Wall seconds | User CPU seconds | Real time | Peak MiB |
| --- | --- | ---: | ---: | ---: | ---: |
| Neo 2 | MAME | 9.04 | 6.76 | 3.3× | 77.1 |
| Neo 2 | MAME STOP | 3.93 | 2.56 | 7.6× | 76.9 |
| Neo 2 | MAME STOP + IRQ | 4.26 | 2.51 | 7.0× | 77.2 |
| Neo 2 | MAME IRQ only | 7.53 | 5.83 | 4.0× | 77.9 |
| Neo 2 | MAME drawing disabled | 7.21 | 5.70 | 4.2× | 77.8 |
| Neo 2 | AlphaSmart Emulator | 0.91 | 0.84 | 33.0× | 23.1 |
| Neo 2 | AlphaSmart Emulator idle skip disabled | 16.35 | 15.60 | 1.8× | 23.1 |
| AS3000 | MAME | 7.53 | 3.99 | 4.0× | 71.0 |
| AS3000 | MAME STOP | 4.60 | 2.22 | 6.5× | 70.8 |
| AS3000 | AlphaSmart Emulator | 9.52 | 8.01 | 3.2× | 13.7 |
| AS3000 | AlphaSmart Emulator idle skip enabled | 0.50 | 0.41 | 60.0× | 13.5 |

On a separate 60-guest-second profile of the workspace MAME binary,
36.6% of sampled Neo executable time was in the STOP handler and 16.0%
in privilege-state updates. The ST7565R pixel reader accounted for 4.1%.
AS3000 also spent 40.4% in STOP. Neo ran at 33.16 MHz during typing,
compared with 16 MHz on AS3000. The higher clock and repeated input
synchronization both increase host work. Drawing alone cannot explain
the difference. Disabling AlphaSmart Emulator's existing Neo idle skip in a disposable
copy of [machine.h](../machine.h) reproduced a large slowdown.

An earlier, lighter-load run with the existing workspace binaries measured
8.0× MAME and 54.5× AlphaSmart Emulator on Neo, 17.5× MAME and 5.7× AlphaSmart Emulator on AS3000.
The builds and host load differed. These figures should not be used as
baselines for the experimental patches.

## Neo display regression

Run `python3 -B check.py build/neo --mame /absolute/path/to/mame` from
the `native/` directory with disk-backed TMPDIR. Timing each emulator process
separately with GNU time excluded Python comparison work. Across three
runs per MAME variant, median MAME time was 4.60 s baseline, 3.91 s with
STOP and 2.50 s with STOP plus IRQ suppression. The paired AlphaSmart Emulator process
took a median 1.96 s across nine runs. All nine comparisons passed exact
controller RAM and flags, including three stable samples and the full
264×65 panel. The runners use different automation and completion points.
This measures one boot-and-type regression, not full suite throughput.
