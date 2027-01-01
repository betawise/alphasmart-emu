# MC68000 execution by reference

Use the [local checkout audit](../local.md) for QEMU and Unicorn development.
The original archive-based results below use a different Unicorn revision.

Run from the workspace root with the [pinned four-core dependencies](../singlestep/README.md)
and Python 3.10 or later. The comparison has no firmware dependency.

```sh
bash alphasmart-emu/tests/m68000/singlestep/run.sh betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b --semantic
```

Use `--details` after `--semantic` for zero-based cases. The
[scorer](compare_cores.py) executes the [manual reference](README.md)
once per initial state and compares all five probe runs. The extra run
checks the actual 68000 slot of the pinned Unicorn version, since the
[public CPU selection](../cores.md) initializes a 68020. The probes
record every final byte unequal to the v1 memory image so the scorer
can reconstruct final memory without losing a second difference.
The corpus is a compression base and a separate compatibility target.
It supplies no expected value to the instruction evaluator.

## How to read the counts

* Normal cases expect no exception, use valid decimal digits, and exclude
  index bit 8, nonzero static bit-number high bytes and LINK/UNLK with
  A7. Ignored scale bits remain in scope per Motorola §2.4. Undefined
  flags are masked in both live and stacked SR.
* A wrong event counts once. Only compare resulting registers and memory
  on matching events. This avoids charging an unexpected trap again for
  changes to the PC, stack and RAM. An RTE request (256) is an internal
  host event, not a 68000 vector.
* On vector 3, check frame placement before interpreting the fields.
  The manual uses the faulting opcode for the disputed instruction word.
  The compatibility comparison uses the [observed word](debugtool.md).
  An absent or wrong-length frame has no comparable saved-PC/IR score.
  Unicorn returns events to the host and supplies no system frame.
* Compatibility rows overlap. Each has its own denominator. Invalid BCD
  results are checked only when execution completes. The target byte and
  X/Z/C are separate from undefined N/V. The raw case listing reports
  per-field or per-metric differences. The normal instruction comparison
  checks final state, not cycle timing, write order or equal-value writes.

## Reproduction checks

The rerun disables indirect translation-block chaining in the disposable
Unicorn build. Merely limiting each block to one instruction can let an
indirect jump continue into an already cached target before the host
loop stops. The [adapter](../singlestep/adapters.py) exits at the jump
with the updated guest PC. This does not replace guest arithmetic.

The optional [DebugTool experiment](debugtool.md) tests the disputed
word with two independent markers and a longword control. That experiment
uses the built applet and private AS3000 firmware. It is separate from
the firmware-free comparison.

## Findings on individual instructions

* Musashi's normal CCR differences are DIVS and DIVU with C still set
  on overflow. The manual leaves N/Z undefined there and requires C
  clear. The three unexpected Line F results use $F620, $F621 and $F625.
  Musashi reports a write fault on CLR and MOVE from SR where Motorola
  specifies a destination read first. UNLK user-stack writeback before
  a failed frame read is reported as a sequencing observation.
* QEMU's normal differences include EORI/ORI to SR, STOP, MOVE to SR
  and RTE retaining reserved bits. The remaining families are ADDX.B,
  SUBX.B and TAS with A7, memory ASL.W, ASR.W and LSR.W, and six Bcc
  words with byte displacement $FF. In LSR.W case 71 the expected
  high byte is $58 and QEMU stores $D8. These cases complete without
  a trap and can change actual program output.
* On CHK, QEMU sometimes skips source register writeback on the trap
  path. CHK case 2 leaves A2 two bytes below the reference. Separate
  from that issue, a noncanonical indexed extension can divert CHK
  to vector 3. The hardware interpretation of noncanonical extensions
  is reported separately from canonical exception counts.
* The public Unicorn CPU selection also applies later-model index
  scaling. Normal MC68000 code relies on ignoring those bits. Both
  Unicorn selections reject RTR and TRAPV, and RTE can surface as
  event 256. The actual 68000 slot is a control for this particular
  upstream revision, not a portable CPU identifier.

## Ordinary documented execution

Out of 223,568 cases expecting normal completion, the following differ
from the independent evaluator. Columns after Any can overlap. SP combines
USP and SSP. A wrong event suppresses comparison of the remaining fields.

| Core | Any | Event | D | A0–6 | SP | CCR | Upper SR | PC | RAM |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Moira | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Musashi | 891 | 0 | 0 | 0 | 0 | 891 | 0 | 0 | 0 |
| QEMU | 5,874 | 6 | 0 | 0 | 636 | 695 | 4,937 | 0 | 723 |
| Unicorn slot 0 | 8,421 | 3,141 | 0 | 0 | 2,003 | 695 | 4,343 | 68 | 723 |
| Unicorn API | 15,425 | 3,313 | 841 | 749 | 2,155 | 4,129 | 4,342 | 382 | 4,921 |

Musashi has 530 DIVS and 361 DIVU cases here. Another 62 such failures
occur with index bit 8 set. This accounts for all 953 carry differences
in the earlier unrestricted comparison. The 68 remaining PC differences
on slot 0 are JSR (A7). The target is four bytes below the expected PC.

## SingleStepTests compatibility

These are differences from the observed corpus, irrespective of whether
the behavior is portable. A matching result on a noncanonical instruction
does not establish that silicon has the same behavior.

| Observation | Moira | Musashi | QEMU | Unicorn slot 0 | Unicorn API |
|---|---:|---:|---:|---:|---:|
| Noncanonical or A7 frame alias, 11,277 cases | 0 | 388 | 10,945 | 10,945 | 10,831 |
| Index bit 8, 9,628 cases | 0 | 62 | 9,628 | 9,628 | 9,514 |
| Static bit-number high byte, 1,106 cases | 0 | 0 | 1,100 | 1,100 | 1,100 |
| LINK/UNLK A7, 636 cases | 0 | 326 | 310 | 310 | 310 |
| Invalid decimal byte or X/Z/C | 0/5,697 | 448/5,697 | 2,492/5,573 | 2,492/5,573 | 2,651/5,697 |
| Undefined flags when defined fields match, excluding invalid digits | 0/5,279 | 1,680/4,326 | 3,125/4,587 | 2,368/3,737 | 2,266/3,560 |
| Stacked word in disputed cases | 0/120 | 120/120 | no comparable frame | host | host |
| Address-error saved PC | 1,700/55,606 | 28,165/47,050 | no comparable frame | host | host |
| Fault-time A0–6 writebacks | 4,330/18,812 | 4,805/18,812 | 58/89 | host | host |

The three noncanonical subgroups overlap. They exclude invalid BCD
digits. QEMU and slot 0 divert 124 invalid BCD cases to an exception.
The public selection differs on additional state in 159 nondecimal cases.
The comparison of undefined flags requires an observable final SR. The
Unicorn host interface excludes expected exceptions from this metric.

Moira's 1,700 saved-PC differences are JSR (762), DBcc (632) and MOVEM
(306). It agrees on all 115 CMPM.L half-updates, while Musashi disagrees
on all 115. Musashi's access-word upper bits differ on all 47,050
comparable frames. On 585 UNLK faults it sets USP to the frame base
plus four. This is classified as partial execution, separate from an
incorrect vector or a documented frame-field difference.

## Exceptions

The canonical subset excludes noncanonical extensions and A7 frame
aliases. The reference predicts the event from initial state. Counts
include only completed runs. A host-only count covers event numbers
alone and cannot certify the stacked state.

| Core | Wrong address event / 50,511 | Any address finding / 50,511 | Other findings / 21,242 |
|---|---:|---:|---:|
| Moira | 0 | 109 disputed IR | 0 |
| Musashi | 8,174 | 10,858 | 3 |
| QEMU | 50,409 | 50,511 | 366 |
| Unicorn slot 0 | 50,409 | host only | 1,250 host only |
| Unicorn API | 50,511 | host only | 1,446 of 21,220 host only |

Across all 55,606 address errors including noncanonical forms, Moira's
only literal manual differences are the 120 disputed words. Musashi
has 8,556 missed vectors and 2,968 read/write classification differences.
QEMU has 50,409 event differences and 5,197 wrong frame positions.
Slot 0 has the same 50,409 event differences. The public selection misses
every address-error vector. Of 21,352 other exceptions, the additional
110 noncanonical CHK cases account for the remaining QEMU and slot 0
event differences. The public selection terminated on 22 Line F cases
in the final pass. Earlier runs had 24. Incomplete cases are not counted
as incorrect returned results.
