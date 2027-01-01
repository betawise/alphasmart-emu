# QEMU and Unicorn checkout baseline

Run from the AlphaSmart workspace root. Both drivers accept `--local`
immediately after the Moira library path. Without that switch the drivers
use the [original archive pins](cores.md#reproduce).

```sh
audit=alphasmart-emu/tests/m68000
library=betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
bash "$audit/run-cores.sh" "$library" --local
bash "$audit/singlestep/run.sh" "$library" --local --both
```

The [source loader](sources.sh) uses the working trees in `./qemu` and
`./unicorn`. Override either with `QEMU_SOURCE` or `UNICORN_SOURCE` to
test a separate checkout or Git worktree. It prints the commit and marks
uncommitted changes. Finish editing before starting a run. Git and rsync
copy the working files including staged, unstaged and untracked sources,
excluding deleted files, ignored build products, Git metadata and submodule
contents. Only disposable copies receive instrumentation. The local switch
also works with the separate corpus and `--semantic` modes.

The execution driver with `--both` runs each probe once, then scores the
same observations against [SingleStepTests](singlestep/README.md) and
the [manual model](semantic/cores.md), in that order. Append `--details`
for case indices. Append `--verbose` to the opcode driver for individual
words. Both runs include Moira and Musashi controls.

## Dependencies

Use the [build prerequisites](cores.md#reproduce) plus Git and rsync.
Set `QEMU_PYTHON` to an absolute Python 3.12+ executable if needed.
QEMU configures offline. With a bare Python installation, point
`PIP_FIND_LINKS` at a directory of build wheels. The baseline used Python
3.14.11 and wheels downloaded with the following command into disposable
storage. These packages are used by QEMU's own build environment.

```sh
python3 -m pip download --no-deps --only-binary=:all: -d "$PIP_FIND_LINKS" \
    setuptools==80.9.0 wheel==0.45.1 pip==25.3
```

Both execution and standalone semantic audits use the pinned
[SingleStepTests revision](corpus.sh) from a shared local checkout
when available. Set `SST_SOURCE` to override the checkout path. The
drivers export that commit, ignoring working edits and branch changes.
A missing revision fails locally. Without a checkout, the drivers fetch
the pinned archive. To initialize the optional checkout once, run

```sh
git init SingleStepTests/m68000
git -C SingleStepTests/m68000 remote add origin https://github.com/SingleStepTests/m68000.git
git -C SingleStepTests/m68000 fetch --no-tags --depth=1 origin 64b253116a3de04aaac4346c43680960dc9b67e5
git -C SingleStepTests/m68000 checkout --detach FETCH_HEAD
```

Musashi and the three QEMU subprojects still come from pinned archives.
Explicit offline archives take precedence over the checkout.
For offline runs set `CORE_ARCHIVES` to their directory
with `mus.tgz`, `keycodemapdb.tgz`, `berkeley-softfloat-3.tgz`,
`berkeley-testfloat-3.tgz` and `sst.tgz`. The local runs need neither
`uc.tgz` nor `qemu.tgz`. Match subproject archives to the revisions in
the selected checkout's wrap files.

The probes run a private system-mode QEMU and verify the linked Unicorn
library path. Keep these instrumented builds separate from the Linux
user-mode `qemu-m68k` used by BetaWise tests.

## Baseline before fixes

Both working trees were clean on `master`. QEMU
[`a8576ec53c`](https://gitlab.com/qemu-project/qemu/-/tree/a8576ec53c3204c6335270e7b71270da272bf56a)
matches the original pin. Unicorn
[`7c5db941`](https://github.com/unicorn-engine/unicorn/tree/7c5db94191defc1e04a4f66f4eb1220903cba837)
differs from the original [dev pin](https://github.com/unicorn-engine/unicorn/tree/8317c393ba318e424240c63a6f845f3002e79334).
The public M68000 selection initializes a 68020 in both revisions.
Slot 0 is the actual 68000 in these builds. Recheck the mapping after
changing CPU selection.

### Decode

All 65,536 words per configuration produced the same category totals as
the [archive run](cores.md). QEMU and slot 0 share 7,554 discrepancies.
The single QEMU-only word relative to slot 0 is $0CFC. Slot 0 alone
differs on $4E76, $4E77, $4E7A and $4E7B.

| Difference | QEMU | Unicorn slot 0 | Unicorn public |
|---|---:|---:|---:|
| Accepted reserved | 4,365 | 4,601 | 5,408 |
| Address error instead of illegal | 2,917 | 2,939 | 3,214 |
| Rejected legal | 16 | 18 | 2 |
| Reserved size assertion | 256 | 0 | 0 |
| Debug or halt | 1 | 0 | 8 |
| Wrong instruction length | 0 | 0 | 16 |
| Wrong Line A/F exception | 0 | 0 | 384 |
| **Any** | **7,555** | **7,558** | **9,032** |

### SingleStepTests v1

All 317,500 inputs were attempted per configuration. The first row
includes differences in undefined flags and noncanonical cases. The
event rows count wrong or missing exception numbers.
Unicorn delivers exceptions to the host, so its frame bytes cannot be
compared. The public selection left 24 Line F cases incomplete after
isolated retries (SIGSEGV). This count has varied between runs.

| Comparison | QEMU | Unicorn slot 0 | Unicorn public |
|---|---:|---:|---:|
| Any difference among 240,542 expected normal completions | 24,090 | 90,559 | 93,999 |
| Both completed normally | 229,777 | 226,642 | 235,893 |
| CCR differs among those completing normally | 7,600 | 71,522 | 78,635 |
| RAM differs among those completing normally | 1,355 | 1,355 | 11,222 |
| Wrong address event among 55,606 | 50,409 | 50,409 | 55,606 |
| Wrong other event among 21,352 attempted | 110 | 1,360 | 1,444 |
| Incomplete | 0 | 0 | 24 |

The archived slot 0 run had 26,637 ordinary differences. The increase of
63,922 on master equals the increase in the CCR count on normal
completions. In MOVE.q case 0
($78A3, MOVEQ #-93,D4), both Unicorn selections returned D4=$FFFFFFA3
but read SR=$A609 instead of $A608. QEMU, Moira and Musashi cleared
carry. Unicorn reported CCR differences on 2,178 of 2,500 MOVEQ inputs
in each selection.

The only source difference under `qemu/target/m68k` between these
Unicorn revisions is in `unicorn.c`. The [dev fix for reading SR](https://github.com/unicorn-engine/unicorn/commit/5d5da5823933c3f8247d226ea863e6ce39c8f106)
preserves lazily computed flags and initializes them on reset. The
observed CCR includes the effect of the public register reader. Check
dev before attributing a discrepancy on master to instruction execution.

### Manual reference

The 223,568 ordinary documented inputs exclude exceptions, invalid
decimal operands and the edge encodings described in the [scoring
rules](semantic/cores.md#how-to-read-the-counts). Undefined flags
are masked. Field counts overlap and require a matching event.

| Ordinary execution | QEMU | Unicorn slot 0 | Unicorn public |
|---|---:|---:|---:|
| **Any difference** | **5,874** | **72,343** | **75,952** |
| Event | 6 | 3,141 | 3,313 |
| D0–7 | 0 | 0 | 841 |
| A0–6 | 0 | 0 | 749 |
| USP | 319 | 320 | 392 |
| SSP | 317 | 1,683 | 1,763 |
| CCR | 695 | 64,617 | 65,659 |
| Upper SR | 4,937 | 4,343 | 4,342 |
| PC | 0 | 68 | 382 |
| RAM | 723 | 723 | 4,921 |

QEMU's 5,874 cases split into 4,937 SR operations (EORI, STOP, ORI,
MOVE and RTE), 636 byte stack operations (SUBX, ADDX and TAS), 295
memory shifts (ASL, LSR and ASR) and six Bcc instructions that raised
vector 4. The controls reproduced 0 ordinary differences for Moira
and 891 for Musashi.

Of 50,511 canonical address errors, QEMU and slot 0 had 50,409 wrong
events. QEMU also misplaced the frame on the other 102. Unicorn public
missed all 50,511. Of 21,242 other canonical exceptions QEMU had 366
state differences, slot 0 had 1,250 event differences and Unicorn public
had 1,444 event differences in 21,218 completed cases.

### Compatibility checks

The following observations compare against the corpus. These rows
can overlap with other categories. The invalid BCD comparison checks
the destination and X/Z/C only when execution completes normally.

| Observation | QEMU | Unicorn slot 0 | Unicorn public |
|---|---:|---:|---:|
| Noncanonical or A7 alias, 11,277 cases | 10,945 | 10,945 | 10,871 |
| Invalid BCD result or X/Z/C | 2,492/5,573 | 2,492/5,573 | 2,651/5,697 |
| Undefined flags on matching defined state | 3,125/4,587 | 2,368/3,737 | 2,266/3,560 |

## Odd instruction fetches

Using the same fetch probe on QEMU `f3417d4680` (the branch displacement
fix) and `89172f8836` (odd PC), exactly 7,644 of 317,500 results changed.
Each went from no exception to vector 3 at a target matching the manual
model's fault address. The cases cover BSR, RTS, RTR, JMP, JSR, Bcc,
DBcc and RTE. All 13 taken $FF cases now fault. The six untaken cases
still complete normally.

Canonical address error event mismatches fell from 50,409 to 42,765
out of 50,511. All 7,746 matching vectors still have the wrong frame
stack pointer. Ordinary documented differences stayed at 5,868 and
first-word differences stayed at 7,539.

## 68000 address error frames

QEMU `d9335d6ccf` adds the seven-word address error frame on top of
`89172f8836`. Across 317,500 inputs, canonical address error cases
matching the manual model rose from zero to 7,038 of 50,511. Of the
43,473 remaining differences, 42,765 had the wrong event. The number
of exact SingleStepTests address error matches rose from zero to
5,812 of 55,606. Ordinary documented differences remained at 5,868
and the decoder still differed on 7,539 words.

For all 7,644 odd target fetches, QEMU matched Moira on supervisor
stack position, opcode, special status word, access address and saved
PC. The stacked SR differed only in reserved bits on 606 RTE cases.
Another 382 indexed JMP and JSR cases with extension bit 8 set already
raised vector 3 during decoding. Those reported the instruction
address instead of the odd target. No data alignment checks were added.

The [call probe](semantic/faults.md#did-the-call-push-a-return-address)
checks whether JSR and BSR pushed a return address before vector 3.
