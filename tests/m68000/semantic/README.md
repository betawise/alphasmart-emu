# Independent MC68000 instruction semantics

[Motorola's Programmer's Reference Manual](https://www.nxp.com/docs/en/reference-manual/M68000PM.pdf)
sections 2, 4 and 6 and [MC68000 User's Manual](https://www.nxp.com/docs/en/reference-manual/MC68000UM.pdf)
section 6 define this executable reference. [The decoder](../manual.py)
enumerates original 68000 forms. [The processor](execute.py), [addressing
and exception code](machine.py) and [integer operations](alu.py) take only
initial registers and memory. No emulator or expected result participates
in prediction. [The comparator](audit.py) then reads the corpus outcome.

## Results

All 317,500 cases in [pinned SingleStepTests v1](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5)
ran. The categories below are exclusive in order from top to bottom.

| Category | Cases | Findings against the manual |
|---|---:|---:|
| Address error | 55,606 | 120 stacked instruction words |
| Invalid packed-decimal input | 5,697 | 0 on remaining defined state |
| Noncanonical extension or A7 as frame register | 11,387 | 0 under stated interpretation |
| Remaining documented cases, including other traps | 244,810 | 0 |

**All 120 findings occur on MOVE.W writes to an odd predecrement
destination.** This is every such write fault in the corpus. MC68000UM
§§6.3.9.1 and 6.3.10 and Figure 6-7 describe saving the internal copy of
the instruction's first word at SSP+6. In all 120 cases the frame instead
contains the word following the complete instruction, including any
extensions. For case 3, MOVE.W (A7)+,-(A3) at $BB2EB2, the word at
$996F70 is $5767 rather than $371F. The failing write targets $66A3D55D.
All 108 corresponding MOVE.L write faults stack the original opcode.

This is a discrepancy with a literal reading of the manual. An internal
instruction register could have advanced before the write. The corpus
comes from MAME and the [Moira run](../singlestep/README.md) also agrees
on those frame bytes. The [AS3000 hardware test](debugtool.md) subsequently confirmed the
following word with two markers and the original opcode on MOVE.L.
Keep the literal manual discrepancy visible and preserve the corpus
behavior for compatibility. The [follow-up probe](faults.md) tests
address-register writeback and the saved PC. The [batch version](batch.md)
runs all 14 cases in one DebugTool call. The [reported hardware results](batch.md#hardware-readback)
match Moira in all 14 cases. The [checksum probes](dispatch.md) also
cover 524,288 byte arithmetic executions.

## Compatibility observations

The following counts overlap. Use `--observations` for zero-based case
indices, actual address-error frames, undefined bits, nondecimal result
bytes and CCRs, and differences from the instruction-level calculation.

* **Flags.** Mask only N/V on BCD, N/Z on divide overflow, N/Z/V on
  divide by zero, Z/V/C on CHK and also N on a successful CHK. Apply
  the mask to live and stacked SR. 10,976 cases have undefined bits.
  X and defined carry or sticky Z remain checked.
* **Decimal.** All 1,803 valid packed inputs agree. Extending decimal
  arithmetic to digits A–F gives different result bytes in 3,350 of
  5,697 cases. That extension is diagnostic only. Preserve the corpus
  values. Check the other registers, upper destination bits, write
  addresses and unrelated memory even on these inputs.
* **Extensions.** Motorola §2.4 explicitly describes ignoring scaling on
  the original CPU. 22,403 cases use nonzero scale bits. Separately,
  14,957 set index bit 8 and 1,106 use a nonzero high byte in a static
  bit-number extension. The reference uses a brief index and ignores
  the bit-number high byte. 636 LINK/UNLK cases alias A7. LINK saves
  the original SP and UNLK leaves the popped value in A7.
* **Partial execution.** On 115 CMPM.L first-read faults the source
  advances by two bytes. Case 4 in CMP.l ($B38C) leaves A4 at $B93455D9
  from $B93455D7. In 4,690 cases an address update is absent and in
  632 the DBcc counter remains unchanged. 252 MOVE faults have partial
  flag changes. These are observations of internal sequencing.
* **Stack frames.** All 55,606 vector 3 cases agree on vector, access
  direction and function code. 1,874 predecrement longword accesses
  fault on the low word first. The unused high 11 bits of the access
  word always match the stacked instruction's high bits. The saved PC
  differs from the decoder cursor 30,878 times. Check the documented
  2–10 byte range for data faults. A failed instruction fetch has no
  single specified displacement. Preserve each value for comparison.

## Reproduction and scope

From the workspace root, with Python 3.10+, Bash, curl and tar, run

```sh
bash alphasmart-emu/tests/m68000/semantic/run.sh --details
PYTHONPATH=alphasmart-emu/tests/m68000 python3 -B -m unittest discover -s alphasmart-emu/tests/m68000/semantic
```

The driver fetches the pinned archive into disposable disk scratch.
Set CORE_ARCHIVES to a directory containing sst.tgz for offline use.
Add `--strict` to return status 1 on findings. No AI, ROM or emulator
build is required.

The corpus covers 41,766 distinct first words and every manual row except
the dedicated ILLEGAL word. It has no divide-by-zero exception. The
[tests](test_semantics.py) exercise both omissions and dispatch all
65,536 first words with synthetic zero-filled extensions. Dispatch
coverage does not prove every operand, flag combination or execution path.

Compare D0–D7, A0–A6, both stacks, SR, PC, final RAM, committed byte
addresses (including equal-value writes), synchronous vectors and frames.
The 24-bit external bus wraps independently of 32-bit registers. Convert
the corpus's prefetch PC by subtracting four except after successful STOP.
Stop before subsequent tracing. RESET has no modeled external devices.
This is an instruction-level reference. It does not model cycle timing,
prefetch contents, complete bus ordering, interrupt arbitration, external
bus errors, double faults or subsequent execution after STOP.

[Four-core results](cores.md) separate documented behavior from
SingleStepTests compatibility. The [DebugTool probe](debugtool.md)
checks the disputed instruction register on an AlphaSmart.
