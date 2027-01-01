# MC68000 execution audit

The [pinned v1 corpus](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5)
contains 317,500 cases in 127 files, covering 41,766 distinct first words.
This runs every case. It samples operand values, extension words and CPU
states. The separate [legality audit](../cores.md) covers every first word.

## Ordinary instructions

Of 240,542 cases expecting no exception, these counts differ from the
corpus. Each case counts once under **Any**. The other columns overlap.
SP includes both stack pointers. Event includes internal exits such as
Unicorn's RTE request 256. A spurious trap can also change RAM and SR.

| Core | Any | Event | D0–7 | A0–6 | SP | CCR | Upper SR | PC | RAM |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Moira | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Musashi | 4,591 | 0 | 187 | 0 | 0 | 4,153 | 0 | 0 | 587 |
| QEMU | 24,090 | 10,765 | 1,929 | 1,427 | 11,711 | 14,734 | 13,029 | 10,765 | 12,120 |
| Unicorn slot 0 | 26,637 | 13,900 | 1,929 | 1,427 | 5,081 | 16,564 | 4,983 | 13,968 | 7,233 |
| Unicorn API | 33,432 | 4,649 | 2,823 | 2,014 | 4,591 | 18,468 | 4,979 | 12,196 | 11,678 |

Restricting both sides to normal completion separates result errors from
exception delivery. The denominator now varies. The last column counts
cases differing **only** in selected undefined flags.

| Core | Both completed | Any difference | CCR | RAM | Undefined only |
|---|---:|---:|---:|---:|---:|
| Moira | 240,542 | 0 | 0 | 0 | 0 |
| Musashi | 240,542 | 4,591 | 4,153 | 587 | 2,864 |
| QEMU | 229,777 | 13,325 | 7,600 | 1,355 | 4,655 |
| Unicorn slot 0 | 226,642 | 12,737 | 7,600 | 1,355 | 4,655 |
| Unicorn API | 235,893 | 28,783 | 15,707 | 11,222 | 4,525 |

* Musashi's remaining 1,727 cases divide exactly into 953 DIVS/DIVU
  overflows with C set, 326 LINK A7 stack writes and 448 cases with invalid
  BCD digits. LINK case 9 stores $00F4A38C instead of the original
  $00F4A390. The first differing byte is at $F4A38F.
* QEMU and both Unicorn selections mishandle byte stack predecrements.
  SUBX.b case 7 ($9F0F) uses -(A7) twice. USP starts at $54EDE4.
  All three finish at $54EDE2 instead of $54EDE0, leave $8A instead of
  $04 at $54EDE0 and produce SR $0619 instead of $0600. The manual
  requires two bytes per stack predecrement (section 2).
* QEMU and slot 0 report 9,659 unexpected vector 3 events each. For
  example, ADD.b case 1 ($D334 $BFE4) uses an indexed extension with
  bit 8 set. QEMU's gen_lea_indexed treats it as a full extension and
  rejects it on 68000. The corpus executes the brief form. Reserved
  encoding bits warrant separate treatment from documented behavior.
  Both also raise vector 4 for 1,100 ordinary bit operations.
* QEMU exposes reserved SR bits, for example $1AD7 vs $0217 in MOVEtoSR
  case 2. Both Unicorn selections report illegal instruction for RTR
  and TRAPV. The [public CPU selection](../cores.md) initializes a 68020
  in this revision. Slot 0 selects the intended 68000 for comparison.

## Exceptions

| Core | Wrong or absent vector among 55,606 address errors | Any address-error difference | Wrong event among 21,352 other exceptions | Other final-state differences including events |
|---|---:|---:|---:|---:|
| Moira | 0 | 6,030 | 0 | 0 |
| Musashi | 8,556 | 55,606 | 3 | 3 |
| QEMU | 50,409 | 55,606 | 110 | 1,233 |
| Unicorn slot 0 | 50,409 | host delivery | 1,360 | host delivery |
| Unicorn API | 55,606 | host delivery | 1,446 of 21,330 completed | host delivery |

Unicorn reports exceptions to its caller. No synthetic exception frames
are supplied. The public selection terminated with SIGSEGV for 22 Line F
cases even on isolated retries. They have no result and are excluded
from mismatch counts. The incomplete count varied between runs. The slot 0 run completed every case.

Moira's 4,330 address register differences all have an observed value
two bytes below the expected value. For ADD.w case 11, (A6)+ faults
with A6 still $D8484BBB, while the corpus expects $D8484BBD. The other
1,700 cases first differ in the saved PC at frame offset 12 or 13
(762 JSR, 632 DBcc and 306 MOVEM). The [hardware probes](../semantic/faults.md) distinguish the two
predictions. Musashi's three other exceptions are Line F words
$F620, $F621 and $F625. QEMU's 110 are CHK cases reporting vector 3
instead of 6.

## Reference checks and limits

SingleStepTests uses MAME's microcoded core. Its [caveats](https://github.com/SingleStepTests/m68000/blob/64b253116a3de04aaac4346c43680960dc9b67e5/README.md)
include TAS timing and TRAPV. [Preparation](prepare.py) checks prefetch
against RAM, vector 3 against failed bus cycles, and first words against
[the manual table](../manual.py). Only the 5,000 deliberate A/F traps
are outside the table. Every TRAPV decision matches V. All MOVEQ register,
PC and SR results, normal DIV carry clears and ADDX.b/SUBX.b stack
decrements pass independent checks. [Decimal checks](decimal_cases.py)
verify results and X/Z/C for 1,803 valid packed inputs. The remaining
5,697 use at least one nondecimal digit.

The [Motorola manual](https://www.nxp.com/docs/en/reference-manual/M68000PM.pdf)
leaves N/V undefined on BCD, N/Z undefined on divide overflow, and
N/Z/V/C undefined on a successful CHK. These are the only relaxations
reported under undefinedOnly. Raw comparisons retain all bits. The
corpus had no divide-by-zero exception. These checks cover selected
rules and leave undocumented behavior open.

The runners initialize D0–7, A0–6, USP, SSP, SR and PC, use a 24-bit
big-endian bus, and compare touched pages against initial RAM overlaid
with final RAM. Unspecified bytes start at zero. They subtract four from
the corpus prefetch PC, except after a successful STOP where the recorded
address already points past its immediate. The boundary precedes a
subsequent trace exception. QEMU executes one atomic step and handles
any internal RTE request. If execution completes with an odd PC, the
runner probes the next fetch so QEMU can raise vector 3. If the fetch
succeeds, the adapter stops before a second opcode can execute. The
runner then dispatches any synchronous exception.
Unicorn uses one instruction per translation
block and stops at block exit or interrupt. [Adapters](adapters.py)
instrument private sources. No instruction arithmetic is replaced.
This measures final byte values, excluding write order, equal-value
writes, bus cycles, timing, final prefetch and subsequent halt behavior.

## Reproduction

Use the [local checkout audit](../local.md) for QEMU and Unicorn development.
The original archive-based results use a different Unicorn revision.

Use a little-endian Linux host with the [same dependencies and Moira
library](../cores.md). Run from the workspace root. The standalone
driver needs no firmware or AI. For offline builds add sst.tgz from the
pinned revision to CORE_ARCHIVES alongside the existing archives.

```sh
bash alphasmart-emu/tests/m68000/singlestep/run.sh betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
python3 -B -m unittest discover -s alphasmart-emu/tests/m68000/singlestep
```

Append `--details` to the first command for zero-based case indices,
expected/actual register and event values, and the lowest differing
RAM address and byte. The default prints group and family counts.
The driver reports incomplete public Unicorn cases separately and
cleans up scratch builds and raw outputs on exit.

Append `--semantic` before any `--details` option for the
[independent reference and compatibility comparison](../semantic/cores.md).
