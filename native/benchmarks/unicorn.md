# Unicorn on BetaWise arithmetic and board memory

Historical measurements; the backend remains experimental. Current builds
keep Moira as the default and expose optional Unicorn targets when configured
with `UNICORN_ROOT`. The board implementation is not part of routine
integration or acceptance.

Keep the current Moira runner for the single smoke test. Unicorn 2.1.4
benefits from reusing translated code across many calls. The current
suite invokes the function once. The [AS3000](#as3000-board-prototype) and [Neo](#neo-board-prototype) comparisons
measure longer firmware runs with peripheral emulation.

## Runtime and arithmetic checks

From the native directory use the [experiment build](cpu-comparison.md#optional-experiments),
Python with pyelftools and Unicorn 2.1.4, and a BetaWise checkout with
the installed toolchain and `tests/moira/build/runner`. Supply absolute
paths. The matrix also needs the m68k-linux-gnu binutils.

```sh
python3 -B benchmarks/unicorn-bench.py "$build/flat-moira" \
  --betawise "$betawise" --memory --trials 10 \
  --cross "$betawise/toolchain/build/install/bin/m68k-elf-"
```

At BetaWise `5815022`, [the harness](unicorn-bench.py) uses the original
Moira test loader, compiler options and assertions for
`tests/toolchain/runtime-smoke.c`. The second build omits just the first
four integer groups in a disposable copy. Both passed, including the
12-byte long double paths, NaN comparisons, signed zero, subnormal,
infinity and overflow checks. All three Unicorn memory configurations
matched the original runner's return PC, 512 KiB RAM and 16 data and
address registers. The separate matrix checked all 36,478 rows against
BetaWise's masked result and condition-code oracle with zero mismatches
on Moira, default Unicorn and split Unicorn. These tests do not check
cycle timing or every possible floating-point input.

The timed runs use the same linked functions with a small guest loop
that checks each return value. One fresh engine per sample, ten trials,
rotating and reversing order. Median wall milliseconds include initial
translation and execution, excluding compilation, host startup, image
loading and result comparison. Timed Moira uses the native flat runner
at `-O2`. The CPU column uses Unicorn's default 68000 translation.
Virtual uses `UC_TLB_VIRTUAL` alone. Split adds a page-fill callback
that grants read and write together for data above or at 128 KiB and
allows execution below it. This layout is specific to these fixtures.

| Guest workload | Moira | CPU | Virtual | Split |
| --- | ---: | ---: | ---: | ---: |
| Complete runtime once | 0.219 | 6.161 | 6.083 | 5.868 |
| Complete runtime ×512 | 84.100 | 71.088 | 73.697 | 29.632 |
| Floating-point groups once | 0.205 | 4.601 | 4.838 | 4.835 |
| Floating-point groups ×512 | 72.994 | 48.285 | 56.072 | 23.046 |
| Read and sum 1 MiB | 50.159 | 6.029 | 5.305 | 5.972 |
| Fill 1 MiB | 42.105 | 66.378 | 6.659 | 7.219 |
| Original 1 MiB transform | 76.214 | 126.419 | 69.828 | 69.028 |
| Source moved by 16 KiB | 77.307 | 71.149 | 11.769 | 12.759 |

A separate control re-entered the one-call floating-point loop ten times
per engine, with an external deadline instead of an emulation timeout.
Across 15 engines, split mode took 4.64 ms on first entry and 0.064 ms
on subsequent entries. Host load varied. The crossover depends on code
reuse and the mix of operations.

## Why the copy was slow

1. The original buffers at 0x100000 and 0x800000 are 7 MiB apart.
   Unicorn indexes its [software translation cache](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/include/exec/cpu_ldst.h#L98-L107)
   by page number with a mask. With [256 initial slots](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/include/exec/cpu-defs.h#L85-L86)
   and [4 KiB pages](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/target/m68k/cpu-param.h#L17),
   both streams compete for the same slot on every byte. Moving the
   source four pages breaks that pattern. The table can resize.
2. The [68000 mapping](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/target/m68k/helper.c#L504-L510)
   includes execute permission with the MMU disabled. Unicorn treats
   [RAM as clean](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/include/exec/ram_addr.h#L70-L73)
   and [keeps executable translations on the store handling path](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/accel/tcg/cputlb.c#L1189-L1216).
   Virtual translation lets a data fill omit execute. With no custom
   fill it [grants one access type at a time](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/softmmu/unicorn_vtlb.c#L79-L94),
   which hurts alternating reads and writes on the same page.
3. Even a read/write hook restricted to an untouched peripheral range
   raised shifted virtual time from 11.77 to 79.51 ms. The [x86-64
   translator](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/tcg/i386/tcg-target.inc.c#L1765-L1771)
   routes memory through helpers when memory hooks are present.

## Board implications

Apply [the traffic counters](board-traffic.patch) with
`patch -p1 < benchmarks/board-traffic.patch` in a disposable native source
copy, rebuild acceptance and repeat [the editor benchmark](cpu-comparison.md#board-speed)
once per process. Both verified 30 keys. The counters exclude program
fetches and count longwords as two bus words. They model conflicts in a
fixed 256-slot data table. They do not measure Unicorn cache misses.

| Moira workload | RAM and flash reads | Writes | Other bus accesses | Slot conflicts |
| --- | ---: | ---: | ---: | ---: |
| Neo | 3,360,405 | 1,593,463 | 838,826 | 27 |
| AS3000 | 1,646,608 | 831,374 | 96,037 | 29 |

To measure native callbacks with the Linux Python wheel, set `wheel` to
the installed unicorn package directory.

```sh
g++ -std=c++20 -O2 -I"$wheel/include" benchmarks/unicorn-mmio.cpp \
  -L"$wheel/lib" -Wl,-rpath,"$wheel/lib" -l:libunicorn.so.2 -o "$build/mmio"
"$build/mmio"
```

[The device loop](unicorn-mmio.cpp) increments one byte 500,000 times,
checking the result and all one million callbacks. Median milliseconds
over nine trials with RAM and an MMIO port both mapped in every run:

| Mapping | RAM | Native MMIO |
| --- | ---: | ---: |
| CPU | 27.41 | 40.51 |
| Virtual | 124.87 | 117.23 |
| Split | 4.32 | 38.40 |

A board experiment should map ordinary pages directly and use native
MMIO for device pages. It would need to handle RAM code, flash command
modes, executable page invalidation, interrupt deadlines, timers and STOP.
The flat split policy cannot simply be copied onto a board. The memory
figures alone cannot predict full-system speed.

## AS3000 board prototype

The optional [Unicorn backend](../unicorn.cpp) runs the original AS3000
System 3.01 and AlphaWord Plus with the same board, display, media,
keyboard, battery-backed session and Manager code as Moira. This is a
headless experiment. The desktop and default Lua runner use Moira.
[Unicorn 2.1.4](https://github.com/unicorn-engine/unicorn/tree/2.1.4)
is a separate GPLv2 dependency. No third-party binaries are included.

From the native directory on Linux, set `moira` to the [pinned core](../README.md),
`as3000` to the private ROM directory with the usual font and Calculator
inputs and `wheel` to the installed unicorn package directory containing
`include/` and `lib/`. The commands below assume a virtual environment with the Python wheel installed.

```sh
wheel=$(python3 -c 'import unicorn, pathlib; print(pathlib.Path(unicorn.__file__).parent)')
cmake -S . -B "$build" -DMOIRA_SOURCE="$moira" -DUNICORN_ROOT="$wheel" \
  -DALPHA_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
cmake --build "$build" -j1
ctest --test-dir "$build" --output-on-failure
"$build/acceptance-unicorn" as3000 "$as3000"
python3 -B compare-unicorn.py "$build" "$as3000" --trials 12
```

### How scheduling works

The adapter maps RAM directly. An identity translation for flash instruction
fetches keeps code in the array. Data accesses use a separate physical MMIO
mapping so firmware can issue flash commands while executing in RAM.
The keyboard matrix and DragonBall registers use native MMIO callbacks.
Line-A and TRAP exceptions stack a six-byte frame. RTE restores it. A
private MOVE from SR samples lazy flags because the [2.1.4 register reader](https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/target/m68k/unicorn.c#L73-L77)
sets the condition-code operation before evaluating the flags.

`UNICORN_BATCH` sets a threshold in estimated CPU clocks. The default of
128 corresponds to 8 microseconds at 16 MHz. Unicorn supplies translated
block lengths without 68000 clocks. This prototype charges six clocks
per fetched word plus four per block. A setting of 1 polls at each block.
The special value 0 enables an instruction hook, charging 12 clocks and
polling per opcode instead. All modes deliver interrupts only at block
boundaries. Block and exception boundaries can overshoot a threshold.
Pending time is flushed on exit. STOP advances via the board's idle
scheduler until an unmasked interrupt or the host deadline.

Set `UNICORN_STATS=1` to print counts at teardown. Polls count active
scheduler checks. Starts count firmware execution entries, excluding
the SR helper. The instruction mode changes both hook frequency and
clock estimation. Its comparison measures the overall scheduling strategy.
The block-only sweep better isolates the cost of checking peripherals.

### Validation and timing

[The comparator](../compare-unicorn.py) uses disposable sessions. It
compares all 240 × 36 pixels at the battery and restart prompts, splash,
blank editor, first letter, resumed document and second letter. Each of
these screens must settle over three equal samples. It also compares
31 frames while typing into the same saved editor and separately checks
all 30 keypresses in document RAM. Five scheduling modes matched all 38
frames. The [firmware-free test](../cpu-test.cpp) checks timer wake,
interrupt masking, status restoration, TRAP and RTE.

The standalone acceptance run also passed Calculator installation,
cancellation, restart, arithmetic and return to AlphaWord. Independently
generated Moira and Unicorn sessions had identical flash. RAM differed by
3 bytes before installation, 5 after installation and 4 after returning
to the editor. The causes are unverified. Display parity does not establish
equivalent timing or identical machine state.

Median whole-process wall milliseconds from 12 interleaved trials per
setting on the development i3-1005G1, GCC 12.2 at -O2. Boot includes
prompt handling, typing, restart, reopening and frame output. Editor
includes startup and 30 guest seconds. Counts come from a separate
editor replay with statistics enabled.

| Core and schedule | Boot and reopen | Editor | Active polls | Interrupts |
| --- | ---: | ---: | ---: | ---: |
| Moira | 279.26 | 142.07 | — | 309 |
| Unicorn per instruction | 226.67 | 128.26 | 4,040,403 | 299 |
| Unicorn per block | 134.29 | 80.44 | 1,283,135 | 313 |
| Unicorn 128 | 121.55 | 68.15 | 302,604 | 313 |
| Unicorn 512 | 115.68 | 65.94 | 86,726 | 313 |
| Unicorn 4096 | 113.22 | 76.96 | 11,769 | 315 |

At 128 the editor took 47% less time than instruction polling and 15%
less than checking every block. Moving to 512 saved only another 3%.
At 4096 the guest executed more blocks and the editor slowed down.
Keep 128 for the prototype.

In a disposable Moira build, counting calls to `Machine::readIrqVector`
and sampling `board.ticks` at the first stopped idle skip gave 309
interrupts and tick 71,291. Unicorn at 128 delivered 313 interrupts
and first stopped at tick 71,385 (2.9 ms later). Its estimated active
cycle total was 45.90 million versus 47.18 million reported by Moira.

This model handles the tested firmware paths. It estimates elapsed time,
can defer MMIO side effects relative to timer advancement and does not
implement the full 68000 exception set. Modified RAM code and reprogrammed
flash have limited cache-invalidation coverage. Keep timing-sensitive
tests on Moira. Neither board comparison covers hardware or external USB/IP.

## Neo board prototype

Use the same build as for AS3000 and point `neo` at the private Neo
media directory, including Calculator. Run from a disposable directory
with absolute paths to the executables, comparator and media.

```sh
"$build/acceptance-unicorn" neo "$neo"
python3 -B "$native/compare-unicorn.py" "$build" "$neo" --model neo --trials 12
```

The AS3000 matrix address falls inside Neo flash. On Neo the adapter
leaves that flash intact and maps both LCD controllers and the USB
register page above the 24-bit boundary. With uninterrupted batches of
4096 estimated clocks the editor failed to reopen and the keyboard
benchmark failed. The adapter now advances time and checks interrupts
at the next block boundary after Neo clock-register accesses. Applying
this only to timer registers or only to RTC registers failed the reopen
check. Applying it to every DragonBall register worked but caused over
56,000 firmware entries at 512 during the editor replay.

All five modes matched Moira at the battery and restart prompts, blank
editor, first letter, reopened document and second letter. Each capture
requires three identical frames. The comparison includes all 264 × 65
output samples, with no cursor masking. All 31 shared-session frames
also matched and the benchmark checked each of 30 keypresses in RAM.

Calculator installation, restart, arithmetic and return to AlphaWord
passed at 128. Independent sessions had identical flash. RAM differed
by 4 bytes before installation, 26 after installation and 61 on return
to the editor. The cause of those differences is unresolved.

Using the same temporary Moira instrumentation as for AS3000, the editor
replay delivered 391 interrupts and first stopped at crystal tick 87,935.
Unicorn at 128 delivered 391 and first stopped at 88,871 (28.6 ms later).
It estimated 120.59 million active clocks versus Moira's 120.84 million.
The [instruction comparison](cpu-comparison.md#unicorn-single-steps)
shows why matching screens alone is insufficient for general acceptance.

Median milliseconds over 12 interleaved trials per setting, same build
flags and workload as AS3000. Host load varied, so compare within this
run. The editor includes 30 guest seconds. Polls and IRQs are from a
separate replay. No Lua or desktop overhead is included.

| Schedule | Boot wall | Boot CPU | Editor wall | Editor CPU | Polls | IRQs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Moira | 1150.98 | 1078.29 | 643.87 | 607.50 | — | 391 |
| Unicorn per instruction | 967.87 | 900.59 | 559.02 | 505.58 | 11,595,777 | 379 |
| Unicorn per block | 488.32 | 468.23 | 351.23 | 330.84 | 3,502,026 | 391 |
| Unicorn 128 | 452.55 | 438.20 | 280.22 | 255.47 | 1,029,483 | 391 |
| Unicorn 512 | 387.11 | 366.48 | 272.49 | 255.41 | 514,137 | 391 |
| Unicorn 4096 | 499.19 | 474.36 | 294.94 | 274.57 | 322,015 | 385 |

At 128, the editor used 23% less CPU time than polling every block.
Moving to 512 improved boot time but left editor CPU time essentially
unchanged. At 4096 the editor delivered six fewer interrupts than Moira
and took longer. Keep 128 as the common experimental setting.

### Shared USB transport

Enable `-DALPHA_TCP=ON` for a headless build with Boost headers.
Desktop and Lua configurations already enable this transport. Run the
following from the native source directory with the neotools checkout
on PYTHONPATH if it is outside the usual sibling location.

```sh
cmake --build "$build" -j1 --target acceptance-unicorn
python3 -B check-usb.py "$build/acceptance-unicorn" neo "$neo"
python3 -B check-usb.py "$build/acceptance-unicorn" as3000 "$as3000"
```

At 128 clocks both guests switched from HID to communications mode.
The Manager replies were 0230 on Neo and 0220 on AS3000. The neotools
library read the typed document and wrote 1,286 characters. Both
guests returned the exact text before and after restart. This exercises
the shared [socket implementation](../socket.cpp) and the Python
device bridge over loopback. It omits the kernel USB/IP client, CLI,
wxWidgets and physical USB.

Unicorn shares the board, media, display, session, Manager and socket
sources. CPU mapping, translation, exceptions and interrupt scheduling
live in the adapter.

## Lua applet tests

Add `-DALPHA_LUA=ON` to the [headless configuration](#as3000-board-prototype).
Supply `-DLUA_SOURCE="$lua"` for a local Lua 5.4 source tree. Build both
executables, then run from an initialized BetaWise checkout with its private
fixtures, built SDK and font providers. Use absolute paths for the build
and scratch directories. The USB cases need local loopback sockets.

```sh
cmake --build "$build" -j1 --target alpha-lua alpha-lua-unicorn instrumentation-test
ctest --test-dir "$build" -R instrumentation --output-on-failure
export EMU=alphasmart-emu BETAWISE_EMULATOR="$PWD/tests/alphasmart-emu/run"
export TMPDIR="$scratch" FLASHCARDS_TEST_TMPDIR="$scratch"
for runner in alpha-lua alpha-lua-unicorn; do
    export ALPHA_LUA="$build/$runner"
    "$ALPHA_LUA" tests/lua/check.lua "$PWD/tests/lua"
    python3 -B tests/flashcards/check-emu.py --engine coroutine
    python3 -B tests/filemanager/archive/check-ui.py
    python3 -B tests/filemanager/check-usb-applet.py
    python3 -B tests/filemanager/check-usb-neo.py
    python3 -B tests/filemanager/check-usb-neo.py --neo1
done
```

The [shared binding](../lua.cpp) uses the [instrumentation interface](../instrumentation.h).
Moira retains its inline instruction loop. Unicorn estimates cycles and
yields at translated block boundaries. Requested PC samples split the
block before a listed instruction. AS3000 USB needs the fixture to request
a sample after the keyboard routine saves its registers. Its original
frame-only sampling can miss every safe PC in one block. The fixture
still checks the interrupt mask and PC. Neo already requests samples.
Set `EMU` as above so the harness disconnects the simulated Neo cable.

Unicorn checks RAM code before executing each block. The Neo read-only
USB case reuses stack addresses for different flash routines. Executing
an old translation there restored the wrong registers and returned into
data. Invalidate changed code outside the JIT callback and retry at the
same PC. The [firmware-free smoke test](../instrumentation.lua) exercises
host and guest code replacement, overlapping probes, stack monitoring,
status flags and a stop inside a block.

### Limits

- RAM and instruction taps observe accesses. Only the MMIO path supports
  replacing data. A code tap sees the executing opcode, without 68000
  prefetch. A PC redirect from a tap takes effect at a block boundary.
- Stack measurements include destinations in the monitored range because
  Unicorn can report a push before updating A7. Writes below SP can make
  this conservative. Read the interrupt mask in callbacks and sample
  full condition codes at a stopped boundary.
- Instruction watch stops remain Moira-only. Use Moira for cycle and
  interrupt-sensitive checks. Passing these applet scenarios does not
  resolve the [CPU differences](cpu-comparison.md#which-differences-matter-to-applets).

### Acceptance and timing

Tested BetaWise 5815022 with the AS3000 sampling change above. FlashCards
has a Neo UI only. For each font configuration, retain the first Moira
session's LCD JSON, text and observations in disposable storage. Call
the FlashCards driver's `Compare(..., cross=True)` against each later
`RunSession` before its temporary directory closes. All 301 files matched
byte for byte. Each run used 5,606 stack bytes. Redraw labels and order
matched for all 23 events per configuration, 25 for proportional fonts.
Guest timestamps are excluded from this comparison.

File Manager passed cancel, backup, browse, full and compact on both
models. The UI fixtures checked the controller or bitmap and flash data.
Backup and browse stack peaks matched at 5,616 and 3,376 bytes on AS3000
and 5,632 and 4,656 bytes on Neo. Each of AS3000, Neo and early Neo passed
writable MTP, writable PTP and read-only PTP, including the applicable
codec, transfer recovery and shutdown checks. These are applet socket
tests, separate from the Manager tests above.

On an i3-1005G1 with GCC 12.2, `-O2 -DNDEBUG` and Unicorn 2.1.4 at batch 128,
one sequential pass gave these CPU seconds (user plus system). Time the
`ALPHA_LUA` processes for UI rows and the entire Python driver for USB
rows, including setup and host operations. The shared host varied in
load and speed. Treat the numbers as observations on these workloads.

| Workload | Moira | Unicorn |
| --- | ---: | ---: |
| Neo FlashCards, five configurations | 22.69 | 32.01 |
| AS3000 archive UI, five cases | 7.53 | 8.96 |
| Neo archive UI, five cases | 36.81 | 42.48 |
| AS3000 USB, three cases | 37.43 | 30.10 |
| Neo USB, three cases | 60.39 | 31.80 |
| Early Neo USB, three cases | 64.19 | 41.90 |

Rotating the order of three builds over three no-provider FlashCards
runs, the final Moira binary used 5.06–6.42 CPU seconds (median 6.08)
and Unicorn 6.77–6.86 (median 6.79). The third build was an intermediate
Moira executable with a different layout. Even the unchanged baseline
varied substantially under load. Avoid extrapolating to the full suite.

The final Moira `alpha-lua` matched the pre-change 9405247 executable
byte for byte with the same build path, sources for dependencies and flags.
The Lua runner keeps the original Moira startup sequence to avoid even
changing cold code layout. No runtime CPU selection was added.

### Lua probe and display costs

On the same host, a sampling run of the no-provider FlashCards scenario
showed time in Unicorn memory helpers and PC restoration. The original
runner reported roughly 13 million stack write callbacks against only
1,482 instruction callbacks. In a synthetic loop, even a read hook on an
unrelated flash word raised CPU time from 27–28 ms to 123 ms. The
execution-only hook took 29 ms for the same 1,184,330 iterations.
Repeat with `MOVE.L (A0),D1`, `ADDQ.L #1,D1`,
`MOVE.L D1,(A0)`, `BRA.S` back to the load, A0 in RAM and a tap on an
unread flash word. These timings are specific to Unicorn 2.1.4 on x86-64.

Use `board.on_execute(pc, callback)` for session-long opcode observers.
Unicorn installs a code hook alone. A general read tap also observes data
reads and requires synchronization of the PC in device callbacks.
BetaWise's `onExecute` retains the read-tap fallback on Moira and MAME.
Stack-only writes skip general bus dispatch while still checking both
A7 and predecrement destinations. Omitting stack monitoring altogether
underreported the peak by 3,420 bytes in the diagnostic run.

The comparison rotated the previous Unicorn, optimized Unicorn and Moira
runners across the five FlashCards configurations, using fresh sessions
from one fixture build. Runner CPU totals were 30.18, 26.76 and 27.85 s
respectively. The two Unicorn runs matched all guest redraw timings as
well as the output files and stack peaks. The small difference between
the updated runners is within the variation seen under host load.

The archive UI has a separate cost. In a Neo compact replay, about 35%
of CPU samples were in Lua bytecode execution and 17% in short-string
lookup. The test expanded 16,896 pixels every frame. Reusing the bitmap
when the full two-controller RAM and flag signature repeats preserves
the frame count and pixel predicates. AS3000 uses character DDRAM and
does not use this cache. The USB applet scenarios use neither this pixel
loop nor the FlashCards stack and code probes.

In the Neo compact replay the uncached test took 11.46–14.27 CPU seconds
and the cached version took 4.23. Both executed 27,245,658 blocks and
delivered 67 interrupts. The cache key must come from the same
`NeoLCD.refresh()` that populated the pixel reader. Taking a second
sample in the predicate changed the keypress frame during testing.

## Full BetaWise board suite

With the setup above and prebuilt applets, time each runner separately
from the BetaWise root. Use the same two jobs and leave `UNICORN_BATCH`
unset for the default 128 estimated clocks.

```sh
for runner in alpha-lua-unicorn alpha-lua; do
    ALPHA_LUA="$build/$runner" python3 -Bu tests/profile-suite.py \
        -k -j2 JOBS=2 EMU=alphasmart-emu check-emu
done
```

With the BetaWise harness fixes on b07fb8a and local Unicorn 7c5db941,
both runs passed the Neo and AS3000 suite. All 249 PASS lines matched
after ignoring temporary paths and ordering. Unicorn used 438.17 s wall
and 825.26 s CPU. Moira used 673.00 s wall and 1237.92 s CPU. These are
single runs on a shared host. The comparison covers applet acceptance.
Unicorn still estimates cycles and uses stack painting.

The mixed-heap test observes function entry on Unicorn because a fixed
prologue offset can point inside an instruction. BrainWise waits for
the keyboard STOP and applet focus. The adapter checks translated NOR
against flash after programming begins so self-relocating code cannot
reuse stale blocks. The CPU regression calls a NOR routine before and
after programming a different immediate into it.

For the AS3000 1,100-record stationary packing case, replaying the same
staged image with `UNICORN_STATS=1` took 41.43 s before and 9.15 s after
the adapter changes. Checking the interrupt mask before leaving a block
cut engine starts from 7,433,130 to 153,926. Both runs executed 61,263,445
blocks, took two interrupts, and produced identical flash. The profiler
attributed 28.3 s of the two-job Unicorn suite to compaction limits across
all models and 73.7 s on Moira. Those samples split elapsed time between
concurrent jobs.

### Archive interruption profiles

Run `tests/filemanager/archive/run.py` once with default arguments and
once with `--compressed` under the same environment as the board suite.
For the independent baseline use the BetaWise compatibility script at
703fcd2 with the same executables. For the shared run use the updated
script with `board.pause`. Both modes run the installed backup code,
restart every interrupted image separately, then remove RAM and repeat
the cold scan. A single `--case` still exits at the selected write.

One-job elapsed seconds on the development host, including both models
and the Python drivers, with the applets already built.

| Runner | Raw independent | Raw shared | Compressed independent | Compressed shared |
| --- | ---: | ---: | ---: | ---: |
| Unicorn | 81.00 | 22.68 | 53.55 | 20.13 |
| Moira | 145.97 | 39.88 | 100.63 | 35.76 |

Each comparison matched all 32 PASS lines. In a separate Unicorn replay
all 24 cut images matched their isolated NOR bytes. RAM matched outside
the test's reserved area. Isolated exits overwrite the helper instruction
with a loop. The two AS3000 compressed signature cuts also differed by
41 bytes in the reserved stack area. These measurements cover recovery
from persisted storage, not resuming a running CPU from a saved state.

The direct install driver already waits for each 256-byte write to
return. Removing an extra frame before each chunk and the final command
saved 4,097 frames for a 1 MiB Neo upload. Removing the NOR tap along with
the wait slowed two paired Unicorn append trials. Final
one-job runs of all eight direct cases took 87.38 s on Unicorn and
148.03 s on Moira. Host load varied. Four immediate USB retries before
backoff increased packet traffic with little benefit, so the packet
retry policy stayed unchanged.
