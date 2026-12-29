# 68000 builds and instruction comparisons

## Clean builds

Intel i3-1005G1, Debian GCC 12.2, Release, one build job. Each row is a
single clean build of the headless acceptance and instruction executables.
The sizes in bytes are for `acceptance` alone. Configuration, desktop and
optional comparison tools are outside the timer. Host load can vary.

| Variant | Wall seconds | CPU seconds | ELF | Stripped | Stripped gzip |
| --- | ---: | ---: | ---: | ---: | ---: |
| All models | 188.18 | 180.21 | 5,989,504 | 5,127,128 | 1,183,069 |
| All models with section GC | 150.35 | 149.92 | 5,771,192 | 4,938,648 | 1,107,009 |
| 68000 only | 62.55 | 62.42 | 2,370,568 | 2,026,464 | 531,227 |

The first two rows used the original build at `7d7c4e8`. To reproduce
from the native directory, use a fresh build directory per row and the
[pinned core](../README.md). Use OFF for either all-model run. For GC
append `-ffunction-sections -fdata-sections` to the C++ flags and pass
`-DCMAKE_EXE_LINKER_FLAGS=-Wl,--gc-sections` at configure time.

```sh
cmake -S . -B "$build" -DMOIRA_SOURCE="$moira" -DALPHA_DESKTOP=OFF \
    -DMOIRA_68000_ONLY=ON -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
/usr/bin/time -f '%e %U %S' cmake --build "$build" -j1 --target acceptance cpu-moira
nm -C "$build/acceptance" | grep 'createJumpTable<'
strip -s -o "$build/stripped" "$build/acceptance"
wc -c "$build/acceptance" "$build/stripped"
gzip -nc "$build/stripped" | wc -c
```

The runtime model selector keeps all three tables reachable with GC.
The [build copy](../moira-models.cmake) disables the two later tables
and omits their translation units. Shared helpers still build. The
68000 handler object was byte-identical to the original without GC.

## Board speed

Median wall milliseconds over 18 interleaved trials on each workload,
rotating and reversing the launch order. Each firmware test reuses a
disposable editor session and verifies 30 keystrokes in 30 guest seconds.
The loop checks four million iterations plus STOP and interrupt handling.

| Build | Neo | AS3000 | Loop |
| --- | ---: | ---: | ---: |
| Original all models | 374.0 | 140.3 | 267.5 |
| Updated board linked to the original all-model library | 382.4 | 136.6 | 263.9 |
| Updated board, 68000 only | 373.1 | 136.3 | 261.2 |

The initial table-only change took 4% more paired CPU time on Neo.
The updated board uses the cycle delta returned by Moira and tests each
timer enable bit directly before calling the common timer code. Compared
with the original, median paired CPU time changed by +0.2% on Neo,
−3.2% on AS3000 and −2.4% in the loop. On Neo the middle half of
the paired changes spanned −3.0% to +2.4%. Treat small differences
as noise. In the initial trial with the original board, GC moved Neo
from 370.4 to 386.3 ms, AS3000 from 142.3 to 142.0 ms and the loop
from 276.6 to 277.0 ms.

To repeat, set `runner` to the absolute path to one reference acceptance
binary, `model` to `neo` or `as3000`, and `roms` to its absolute media
directory. Start in a separate empty disposable directory per model.
Use absolute build paths and alternate builds on the same fixture.

```sh
"$runner" "$model" "$roms" --mame-fixture
/usr/bin/time -f '%e %U %S' "$build/acceptance" "$model" "$roms" --benchmark fixture/editor
/usr/bin/time -f '%e %U %S' "$build/cpu-moira" --loop
```

## Instruction timing

[Motorola MC68000 User's Manual, section 8](https://www.nxp.com/docs/en/reference-manual/MC68000UM.pdf#page=120)
gives base clocks without wait states. The [CTest regression](../timing-test.cpp)
checks ROL.L #3 (14), ADD.L D1,D0 (8 including the register-source
footnote), SUBQ.L #1,D1 (8) and BNE.W (10 taken, 12 on exit). The
optional Musashi reference still charges six for that ADD.L.

## Optional experiments

Configure with `-DMOIRA_EXPERIMENTS=ON` and supply the [pinned Musashi
source](../README.md#experimental-musashi-comparison) for the second
vector runner. Build the resulting targets. For the isolated Python
comparison install `unicorn==2.1.4` in a disposable environment and set
`cross` to the absolute m68k-elf- tool prefix. Omit `--cross` to skip
the software float loop.

```sh
python3 benchmarks/unicorn-bench.py "$build/flat-moira" --cross "$cross" --trials 10
"$build/steps-moira" "$vectors"/v1/*.json.bin > "$build/moira.csv"
"$build/steps-musashi" "$vectors"/v1/*.json.bin > "$build/musashi.csv"
```

### Flat memory

See the [BetaWise runtime and memory follow-up](unicorn.md) for actual
soft-float tests, translation settings and board traffic.

[The runner](unicorn-bench.py) times execution from entry to exit,
including first translation in a fresh Unicorn instance. It excludes
process startup, image setup and comparison. Both engines must reach
the exit with the expected D0, D1 and output buffer. No board devices,
interrupt scheduler or host callbacks for memory-mapped I/O are present.

| Workload | Moira median ms | Unicorn median ms |
| --- | ---: | ---: |
| Two million rotate/add iterations | 86.78 | 3.90 |
| Transform and copy 1 MiB | 72.92 | 112.84 |
| 32,768 software float additions using libgcc | 61.30 | 21.38 |

Ten alternating trials per engine. Unicorn is worth considering for
isolated arithmetic tests. The memory result and lack of board timing
in this experiment limit what we can infer about firmware performance.

### Single instructions

Use the binary v1 corpus from [SingleStepTests/m68000 at 64b2531](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5)
as `$vectors`. It was generated with MAME's microcoded core. All 317,500
cases ran. Exclude TAS and TRAPV from the totals below because the corpus
maintainer flags both as unreliable.

[The reader](steps.cpp) checks the starting prefetch against memory and
compares D0–D7, A0–A6, both stack pointers, SR, PC and the specified final
RAM words. It uses a 24-bit external bus and converts the corpus next-fetch
address to account for the two queued words, including the stalled queue
on privileged STOP. Cycle totals are separate. The comparison omits bus
ordering, final queue contents and writes outside the specified RAM.
It measures agreement with one emulator, with no hardware oracle.

Each CSV separates the initial T bit and address-error transactions.
Musashi can take the trace exception before returning from a one-cycle
budget. The vectors stop at the instruction boundary, so mixing those
rows into the main comparison would penalize a difference in stepping.

| T | Address error | Cases | Moira state differences | Moira clock differences | Musashi state differences | Musashi clock differences |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 0 | No | 128,236 | 0 | 3,442 | 2,252 | 4,149 |
| 0 | Yes | 27,811 | 3,011 | 27,811 | 27,811 | 27,811 |
| 1 | No | 128,658 | 0 | 3,417 | 118,508 | 119,074 |
| 1 | Yes | 27,795 | 3,019 | 27,795 | 27,795 | 27,795 |

With T clear and no address error, Moira's clock differences were
DIVS (755), DIVU (754), CHK (658), MULS (628), MULU (623) and BTST
(24). Musashi's state differences were concentrated in BCD and division.
Both cores disagreed with every address-error clock total. Investigate
exception timing separately before relying on either as a timing oracle.

### Unicorn single steps

Configure the [Unicorn build](unicorn.md#as3000-board-prototype) with
`-DMOIRA_EXPERIMENTS=ON`. Use the same pinned binary corpus as above.

```sh
cmake --build "$build" -j1 --target steps-moira steps-unicorn
"$build/steps-moira" "$vectors"/v1/*.json.bin > moira.csv
"$build/steps-unicorn" "$vectors"/v1/*.json.bin > unicorn.csv
```

[The adapter](flat-unicorn.h) selects the 68000 model and wraps the
external bus at 24 bits. Unicorn 2.1.4 crashed inside translation with
a one-instruction budget on sparse inputs, even in the NOP file. The
runner now supplies possible sequential exit addresses and stops on
branch entry. It derives DBcc and RTS targets from the input to avoid
translating unrelated destination bytes. It samples SR through a guest
MOVE after saving the other registers. The runner uses no expected
output to guide execution.

All 317,500 vectors ran. As above, omit TAS and TRAPV from the table.
`events` counts exits reported through Unicorn's interrupt hook,
including guest exceptions and RTE. The flat runner does not synthesize
exception frames. These cases are unscored. A state difference counts
only a completed instruction. `status_only` is a subset of those
differences. Unicorn supplies no 68000 cycle totals.

| T | Address error | Cases | State differences | Events |
| --- | --- | ---: | ---: | ---: |
| 0 | No | 128,236 | 14,231 | 11,594 |
| 0 | Yes | 27,811 | 25,463 | 2,348 |
| 1 | No | 128,658 | 14,324 | 11,775 |
| 1 | Yes | 27,795 | 25,401 | 2,394 |

Of the 14,231 trace-clear, non-address-error differences, 4,577
affected SR alone, including all 418 completed DIVS and DIVU differences.
The other 9,654 affected a register beyond SR or a checked RAM word.
ABCD, NBCD and SBCD account for 3,092 differences combined. Some cases
use invalid decimal digits or nonzero reserved bits in indexed extension
words. These counts measure agreement on randomized vectors. They do
not estimate the error rate of a compiled applet.

A small independent input reproduces a stack difference. With SR
`$2004`, A6 and A7 both `$2000` and longword `$12345678` at that address,
execute `UNLK A7` (`$4e5f`). Moira loads A7 with `$12345678` as in the
corpus and Unicorn leaves A7 at `$2004`. Both agree on the control
`UNLK A6` (`$4e5e`), giving A6 `$12345678` and A7 `$2004`.

The local MAME binary has no result column. Its DragonBall devices
derive from the same microcoded CPU family used to create the corpus.
A rerun on that build could detect version drift. Independent hardware
evidence would be needed to settle disagreements. Keep Moira as the
primary acceptance CPU and run Unicorn selectively for comparisons.

### Which differences matter to applets?

Use the same build and input directories as above. Run the board
checks with disposable sessions. The optional audit target compiles
Moira with counters that are absent from regular builds.

```sh
cmake --build "$build" -j1 --target acceptance-audit steps-moira steps-unicorn
for core in moira unicorn; do
    "$build/steps-$core" --brief-index "$vectors"/v1/*.json.bin > "$build/$core-brief.csv"
done
"$build/acceptance-audit" neo "$neo"
"$build/acceptance-audit" as3000 "$as3000"
python3 -B benchmarks/scan-applets.py "$applets"
```

**Indexed addressing.** The raw vectors include random bits 10–8
in index extensions. Later CPUs use these bits for scaling and full
extensions. A second, explicitly modified run [locates the extensions](index.h)
and clears just those bits in memory, including the expected unchanged
code words. Neither the inputs on disk nor the raw comparison change.
On the same 128,236 cases, Moira again had zero state differences and
3,442 cycle differences. Unicorn went from 14,231 to 6,599 state
differences and from 11,594 to 11,384 unscored events. This is a net
change, since decoding differently can also reveal other differences.

| Family after forcing brief indexing | State differences | What to investigate |
| --- | ---: | --- |
| ABCD, NBCD, SBCD | 3,069 | Decimal operands and flags, including invalid digits |
| MOVE to SR, EORI/ORI to SR, STOP | 2,235 | Reserved SR bits and selection of the active stack |
| DIVS, DIVU | 477 | Status only, especially quotient overflow |
| ADDX.B, SUBX.B | 262 | Byte predecrement through A7 |
| UNLK A7, JSR (A7) | 179 | Stack pointer also used as operand |
| ASL.W, ASR.W, LSR.W | 160 | Memory shifts, including differing written data |
| MOVEM | 82 | Predecrement storing the address register used as base |
| CHK | 72 | Status only |
| Line F | 60 | Exception decoding |
| Bcc | 3 | Branch displacement byte $ff |

The separate raw event count includes 5,587 privilege exceptions,
1,181 line A, 1,160 line F, 1,233 TRAP, 305 RTE, 708 CHK, 204 division
by zero, one address error and 1,215 illegal-instruction exits. Of the
last group 653 were RTR, 536 were immediate bit instructions and 26
were line F. The board adapter handles line A, TRAP and RTE itself.
Counting all exits as successes or all as CPU errors would misrepresent
what the flat runner checks.

**Observed firmware.** [The audit](exposure.h) samples pending opcodes
before execution, so a pending interrupt can cause an extra sample.
These are the boot, typing, restart, Calculator installation, arithmetic
and editor return paths of the native acceptance test.

| Metric | Neo | AS3000 |
| --- | ---: | ---: |
| Samples | 187,260,627 | 117,717,746 |
| UNLK A6 | 40 | 40 |
| UNLK A7 | 0 | 0 |
| DIVU.W D1,D0 | 941,781 | 482,035 |
| Other division, overflow or zero divisor | 0 | 0 |

Neither run saw the nonzero index bits, skipped index reads, tested
reserved SR inputs, decimal instructions, affected memory shift forms,
JSR (A7), byte ADDX/SUBX predecrement through A7 or self-storing MOVEM
predecrement. The SR input check covers immediate forms and MOVE from D0.
These checks identify exposure, with no assertion of instruction parity.

**Applet code.** Point `applets` at a directory of existing ELF builds.
[The scan](scan-applets.py) uses GNU m68k objdump in 68000 mode and
limits the sweep to function symbols with known sizes. In 18 images
with sized functions (two further FlashRam images had none), it found
372,813 candidate sites, including 135 UNLK A6, zero UNLK A7 and 60
division sites. The other stack hazards, affected memory shifts and BCD
forms in the scan were absent. Build variants share code. Inline data
can be misidentified and unsized assembly is excluded. This is a static
sample of local builds. Execution coverage remains unknown.

Use Unicorn for fast feedback on workloads with demonstrated parity.
Keep integration, cycle-sensitive tests and final acceptance on Moira.

**Minimal probes.** To isolate ordinary encodings, use the flat adapters
with a fresh supervisor state (SR $2000), A0 $2000, A7 $3000, D0 $10000
and D1 1. Start each test with word $8000 at (A0). These are emulator
observations without an independent hardware measurement.

| Instruction | Moira | Unicorn |
| --- | --- | --- |
| LSR.W (A0), $e2d0 | memory $4000 | memory $c000 |
| ASR.W (A0), $e0d0 | memory $c000 | memory $c000 |
| ASL.W (A0), $e1d0 | SR $2017 | SR $2015 |
| DIVU.W D1,D0, $80c1 | SR $200a | SR $2002 |
| MOVEM.L A7,-(A7), $48e7 $0001 | stored $3000 | stored $2ffc |

The logical right shift is a data error on a straightforward operand.
Treat new code using memory shifts as a reason to require a Moira run
even during development.
