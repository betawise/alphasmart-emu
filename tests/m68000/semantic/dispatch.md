# DebugTool checksums

Use one program at a time. Back up documents, disconnect USB and verify
the bytes before calling. A transcription error in executable RAM can
reset the device or lose data. Keep the trailing + on each address.
Use Ctrl+G in the hex pane, which supplies the 0x prefix. Type the hex
without separators. For Ctrl+I clear the default ! and leave arguments
empty. Both programs require an even scratch base.

## Register sweep

The [dispatcher](debug-dispatch.S) replaces the earlier batch. Load these
128 bytes at `0x0+` and call **`0x0+`** once. Allow time for completion.
It uses no exception vectors. A correct copy writes only the instruction
slot at 28 hex, the result area at 80–9F hex and the caller's stack.

```text
48E7 3F20 41FA 0066
43FA 0076 7A03 45FA
0018 3498 3C18 7604
7800 7400 7000 1002
7200 3202 E049 44C3
D300 40C0 C046 E148
1001 D880 2E04 E18F
E58F D887 2E04 EC8F
BF84 5242 66D6 22C4
0A43 0010 0803 0004
66C6 51CD FFBA 41FA
0028 7207 7000 EB98
D098 51C9 FFFA 4CDF
04FC 4E75 D300 001F
9300 001F C300 0015
8300 0015 0000 0000
```

The owner measured **7080CA41** on a physical AS3000 after correcting
two input bytes. This matches the combined Moira and MAME AS3000
checksum across 524,288 executions. Only the combined value was
reported on hardware. The individual values below are emulator results.

To compare individual checksums, read 16 bytes starting at each of
`0x80+` and `0x90+`. Each checksum is a big-endian 32-bit word.

| Offset | Operation | X clear | X set |
|---|---|---|---|
| 80 | ADDX.B | 0F005712 | B009E1FE |
| 88 | SUBX.B | 41C7DE4B | FC124E6C |
| 90 | ABCD | 306783E9 | 69901326 |
| 98 | SBCD | FA274C97 | C80D8397 |

Each sweep starts with Z set, N/V/C clear and the indicated X. D1
(destination) runs from 0 through 255. For each D1, D0 (source) runs
from 0 through 255. Both registers have zero upper bits. That gives
524,288 executions. Each table entry at 6C hex contains a one-word
opcode and CCR mask. Only reviewed register operations with this
calling convention belong here. Arbitrary opcodes can alter control
flow, overwrite memory or corrupt the loop.

The sample is the masked CCR in the high byte and the destination in
the low byte. ADDX and SUBX use all five flags. ABCD and SBCD omit N/V
and include invalid digits, so their signatures describe compatibility.
The [host checker](check_dispatch.py) independently calculates ADDX and
SUBX using the manual model. It uses measured emulator signatures for
decimal operations. The accumulator starts at zero, adds each sample,
adds itself shifted left ten, then XORs itself shifted right six. All
steps use unsigned 32-bit arithmetic. The final fold rotates left five
and adds the next signature, starting from zero. Checksums can collide.

## Patch the register sweep for all decimal flags

Start with the 128-byte register sweep above. A previous run leaves
`8300` at `0x28+`. Leave it alone. The dispatcher rewrites that slot
before each operation. Reserve scratch through `0xA7+` inclusive.
Use Ctrl+G for each offset and enter the replacement hex without spaces.
Check all three edits before calling.

| Scratch offset | Original | Replacement |
|---|---|---|
| `0x0D+` | `03` | `04` |
| `0x5B+` | `07` | `09` |
| `0x76+` | `0015 8300 0015 0000 0000` | `001F 8300 001F 4801 001F` |

Call `0x0+` with empty arguments. Moira and the MAME AS3000 DebugTool
dialog both returned **A0D31C87**. This is the prediction for hardware.
ADDX and SUBX retain their original signatures. The final six are:

| Offset | Operation | X clear | X set |
|---|---|---|---|
| 90 | ABCD | 574865B1 | 10DCD507 |
| 98 | SBCD | 0B1EB752 | 1A81300F |
| A0 | NBCD | F9D61265 | 308029D1 |

All five operations use the full CCR mask `001F`. NBCD operates on D1
and ignores D0, repeating each byte 256 times per X state. This keeps
the inner loop unchanged. The 655,360 executions cover initial CCRs
`04` and `14`. Only the separate emulator comparison below tests all 32.
Assemble with `--defsym full_bcd=1` to select the expanded dispatcher.
The default build retains the original hardware probe.

## Exhaustive decimal comparison

Run the [decimal sweep](check-bcd.sh) from the workspace root. Pass a
patched Linux-user QEMU executable and the Moira build used by the
[core audit](../local.md). The cross assembler, linker, objcopy, C++20
compiler, Python and GNU timeout are required.

```sh
bash alphasmart-emu/tests/m68000/semantic/check-bcd.sh \
    qemu/build/qemu-m68k betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
```

The [guest](bcd-sweep.S) embeds the original 128-byte dispatcher. Its
[linker script](bcd.ld) permits guest code writes for the instruction slot.
The [Moira runner](bcd-moira.cpp) intercepts Linux write and exit traps.
The [checker](check_bcd.py) verifies the eight signatures and combined
checksum, then compares each result byte and all five flags individually.
The initial CCR ranges from 0 through 31. Invalid decimal digits are included.

| Operation | Byte inputs | Forms | Executions |
|---|---:|---:|---:|
| ABCD | 65,536 | register, separate predecrements, shared A7 | 6,291,456 |
| SBCD | 65,536 | register, separate predecrements, shared A7 | 6,291,456 |
| NBCD | 256 | all eight data-alterable modes | 65,536 |

QEMU `a2826c83d2` and Moira `96ed6430789d67e9fbafbb1b` matched on all
12,648,448 executions and returned `7080CA41` from the dispatcher.
The hardware checksum covers only the original register sweep. It excludes
N and V on the decimal operations and does not cover NBCD. The additional
comparisons establish emulator agreement for the selected forms.

## Optional replacement loop for the 14 address errors

If the [original batch](batch.md) is installed, replace only the 54
bytes at `0x54+` with the [checksum loop](debug-sum.S). This requires
the original probe and the intact [table](debug-cases.inc) at `0x8A+`.
Do not apply this patch to the register sweep. As before, the fault
probe temporarily changes vector 3. Call **`0x54+`** once.

```text
48E7 3020 45FA 0030
7600 740D 6006 0000
0000 0000 41FA FFC0
20DA 309A 618E 4A80
6B0A EB9B D680 51CA
FFEC 2003 4CDF 040C
4E75 0000 0000
```

The fold uses the full 16-bit PC and A0 deltas from each probe.
Moira returns **52A8A531** and MAME AS3000 returns **E32D0C76**.
The previous hardware readback retained only the low bytes of the
deltas. Its predicted checksum assumes zero high bytes. This loop
leaves any old results at E0 untouched. Restore the original loop to
collect individual results. The previous [error codes](batch.md#run-and-read-back)
still apply.

## Verification

From the workspace root run these checks with the [probe dependencies](debugtool.md).

```sh
python3 -B alphasmart-emu/tests/m68000/semantic/check_dispatch.py
bash alphasmart-emu/tests/m68000/semantic/check-debugtool.sh batch sum dispatch decimal
bash alphasmart-emu/tests/m68000/semantic/check-faults.sh betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
```
