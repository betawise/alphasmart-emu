# MC68000 first-word comparison

Each column covers all 65,536 first words in supervisor mode with zero-filled
extension data. One decoder bug can affect many distinct words.
The [reference](README.md) includes the original 68000 addressing and size
restrictions. All 45,815 ordinary instructions are legal even if the test
data makes them trap.

| Difference | Moira | Musashi | Unicorn API | Unicorn slot 0 | QEMU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Reserved word translated without a decode exception | 0 | 0 | 5,408 | 4,601 | 4,365 |
| Address error instead of illegal instruction | 0 | 0 | 3,214 | 2,939 | 2,917 |
| Wrong Line A or F response | 0 | 8 | 384 | 0 | 0 |
| Rejected legal instruction | 0 | 0 | 2 | 18 | 16 |
| Wrong length for legal instruction | — | — | 16 | 0 | 0 |
| Debug or halt instead of illegal instruction | 0 | 0 | 8 | 0 | 1 |
| Reached internal reserved-size assertion | — | — | — | — | 256 |
| **Total** | **0** | **8** | **9,032** | **7,558** | **7,555** |

## What disagrees

* **Moira** matched every classification.
* **Musashi** executed the MOVE16 handler for $F620–$F627. It should raise
  vector 11. The [handler](https://github.com/kstenerud/Musashi/blob/313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd/m68k_in.c#L7371-L7385)
  lacks a CPU check. Its zero 68000 cycle count is why the probe explicitly
  ends the time slice after one dispatch.
* **Unicorn** assigns value 1 to M68000 in its
  [public enum](https://github.com/unicorn-engine/unicorn/blob/8317c393ba318e424240c63a6f845f3002e79334/include/unicorn/m68k.h#L19-L28).
  Its [initializer table](https://github.com/unicorn-engine/unicorn/blob/8317c393ba318e424240c63a6f845f3002e79334/qemu/target/m68k/cpu.c#L250-L297)
  uses entry 1 for M68020 and entry 0 for M68000. The slot 0 run is a
  diagnostic control for this revision. The public name for 0 is M5206.
  With value 1, $4E74 (RTD) translates, $60FF takes six bytes, and
  $F200–$F37F miss the Line F exception. With value 0, RTD is illegal,
  $60FF is rejected and all Line F words raise vector 11.
* **QEMU** and Unicorn slot 0 disagree with the reference on **7,554
  of the same words**. Only QEMU differs on $0CFC, which reaches the
  reserved-size case. Only slot 0 differs on TRAPV, RTR ($4E76–77) and
  MOVEC ($4E7A–7B). Shared words can still take different paths. For
  $4808, Unicorn selects LINK.L while QEMU selects NBCD with an invalid
  address-register operand. Both should raise vector 4.
* All three translator runs accept 1,437 invalid MOVE encodings. Other
  shared examples include $5008 (byte ADDQ to An), $0E10 (MOVES),
  $42C0 (MOVE from CCR) and $49C0 (EXTB.L). For $4848, QEMU and slot 0
  generate an address error from PEA. The public Unicorn selection
  generates a debug exit for BKPT. The reference requires vector 4.
* QEMU and slot 0 reject $60FF through $6FFF in steps of $100. These are
  valid byte displacements of −1. An odd branch target may subsequently
  raise an address error. QEMU also maps $4AC8 to HALT. The 256 reserved
  size cases are $00C0–$00FF, $0AC0–$0AFF, $0CC0–$0CFF and $0EC0–$0EFF.
  See the [QEMU decoder](https://github.com/qemu/qemu/blob/a8576ec53c3204c6335270e7b71270da272bf56a/target/m68k/translate.c#L5766-L5910).

## Scope

[Moira](moira.cpp) and [Musashi](musashi.c) execute one instruction from
reset with synthetic memory, Dn = 2 and An = $8000. The probes record the
first exception and discard writes. For a legal word, a divide-by-zero,
CHK, TRAP or odd-target exception is distinct from an illegal or Line A/F
decode. The probes do not compare prefetch timing, PC advancement, registers,
flags, or the order of data faults. In particular, zero differences does
not establish correct execution of every legal instruction.

[Unicorn](unicorn.c) and QEMU use the actual system-mode translators.
[Instrumentation](instrument.py) substitutes the first word just before
dispatch, runs one translation per word with fresh TCG operations, then
discards the translation before host code generation. The probe checks
supervisor mode and observes the handler, exception emitted by gen_exception
and bytes consumed. [Analysis](cores.py) checks handler families and lengths
for ordinary instructions. It compares the exception class for reserved
words, even when the handler read extension data before rejecting the word.
An internal QEMU size assertion is intercepted and counted separately.
No guest execution or runtime helper behavior is inferred from translated
code. Varying the extension data can change the results for later CPUs.

## Reproduce

Use the [local checkout audit](local.md) for QEMU and Unicorn development.
The original archive-based results use a different Unicorn revision.

From the AlphaSmart workspace root, supply the directory of the pinned
[Moira](https://github.com/dirkwhoffmann/Moira/tree/a029fe02f748ada12db04375f336a6c195825e0f)
library built by BetaWise with address errors enabled and disassembly off.
Use Linux, Bash, Python 3.12+ with venv for the pinned QEMU, a C/C++20
toolchain, CMake, Make, Ninja, pkg-config, GLib and zlib development files,
curl and tar. Set QEMU_PYTHON to an absolute path if python3 is older.

```sh
bash alphasmart-emu/tests/m68000/run-cores.sh betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
```

[The driver](run-cores.sh) downloads pinned codeload sources into private
disk scratch, instruments only the copies, builds serially, and removes
them on exit. Set CORE_ARCHIVES to an absolute directory containing the
same mus.tgz, uc.tgz, qemu.tgz, keycodemapdb.tgz, berkeley-softfloat-3.tgz
and berkeley-testfloat-3.tgz archives for offline use. Subproject revisions
come from QEMU's wrap files. No firmware, AI service or Python analysis
packages are needed. Append `--verbose` to print each differing word
or `--strict` to fail if any differ. Incomplete or unordered probe output
always fails.

The separate [public API check](model.c) links against an uninstrumented
library. Compile with `cc model.c -lunicorn -o /path/to/scratch/model` from
this directory and run the resulting executable. The upstream revision
executes RTD under ID 1 and traps under ID 0. Debian 2.0.1.post1-1+b1
traps under both IDs. Both builds accepted LINK.L and rejected TRAPV and
RTR in this check. The table above uses the pinned upstream build.
