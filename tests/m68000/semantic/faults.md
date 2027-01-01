# AS3000 address-error writeback and saved PC

The [original probe](debugtool.md) returned 4E71 / 2100 / 7055 on the
owner's AlphaSmart 3000. The [DragonBall EZ manual](https://www.nxp.com/docs/en/reference-manual/MC68EZ328UM.pdf#page=20)
identifies an MC68EC000 core. The [VZ manual](https://www.nxp.com/docs/en/user-guide/MC68VZ328UM.pdf#page=32)
describes its FLX68000 as identical to the MC68EC000. The same result
on Neo is plausible. No Neo measurement has been reported.

These tests sample the behavior behind the 6,030 differences. They do
not load the original random CPU states. The 4,330 A-register differences
all involve word postincrement. In every case SingleStepTests advances
the register by two and Moira leaves it unchanged. The 1,700 saved-PC
differences comprise 632 DBcc, 762 JSR and 306 indexed MOVEM loads.

Use the [batch version](batch.md) to run all 14 in one call. The
instructions below run them individually.

## Install once

Back up your documents. Use BetaWise DebugTool on an idle device, with
USB disconnected. This temporarily masks ordinary interrupts and changes
the address-error vector. A typo in supervisor code can cause a reset or
data loss. Reserve the first 128 scratch bytes. All offsets below include
the trailing plus sign. Omitting it would select low system memory.

If the original routine is still intact apart from the control edits,
use **Ctrl+G** in the hex pane to apply these three patches. The prompt
already provides the 0x prefix. Type the hex digits without separators.

| Scratch address | Replacement words |
|---|---|
| `0x2A+` | `4A58 4E71 70FF` |
| `0x32+` | `202F 000A 6008` |
| `0x40+` | `2E49 43FA FFE6 9089 4840 43FA 0019 91C9 3008 60E4` |

For a fresh install or verification, the entire routine at `0x0+` is

```text
40C1 70FE 0801 000D
6734 007C 0700 2F38
000C 224F 41FA 001C
21C8 000C 70FD B1F8
000C 6614 41FA 003F
7000 4A58 4E71 70FF
6006 202F 000A 6008
21DF 000C 46C1 4E75
2E49 43FA FFE6 9089
4840 43FA 0019 91C9
3008 60E4
```

Verify all 84 bytes and an even scratch start before calling. In
**Ctrl+I** erase the default `!` and enter `0x0+` as the function,
leave the arguments empty and select **Call**. Always invoke `0x0+`.
Stop on a reset or unexpected behavior. FFFFFFFE means user mode,
FFFFFFFD means vector readback failed and FFFFFFFF is the fallback
for a short instruction that fell through. The six-byte MOVEM variants
occupy the fallback word too, so a zero result would be inconclusive.

## First four calls

The first test is already installed. For each subsequent row, replace
**all six bytes** at `0x2A+`, then call the original entry. Upper four
hex digits are the byte offset of the saved PC from the test instruction.
Lower four are the change in A0 in bytes. Both are modulo 65536.

| Instruction | Slot words | SST / MAME | Moira |
|---|---|---|---|
| TST.W (A0)+ | `4A58 4E71 70FF` | 00020002 | 00020000 |
| DBF D0, odd target | `51C8 0001 70FF` | 00040000 | 00020000 |
| JSR displacement(A0) | `4EA8 0000 70FF` | 00040000 | 00020000 |
| MOVEM.W indexed(A0) to D0 | `4CB0 0001 0000` | 00080000 | 00040000 |

## Additional controls

| Instruction | Slot words | SST / MAME | Moira |
|---|---|---|---|
| CLR.W (A0)+ | `4258 4E71 70FF` | 00020002 | 00020000 |
| ADD.W D0,(A0)+ | `D158 4E71 70FF` | 00020002 | 00020000 |
| ADDI.W #1,(A0)+ | `0658 0001 70FF` | 00040002 | 00040000 |
| MOVE.W (A0)+,D0 | `3018 4E71 70FF` | 00020002 | 00020000 |
| JSR indexed(A0) | `4EB0 0000 70FF` | 00040000 | 00020000 |
| JSR displacement(PC) | `4EBA 0001 70FF` | 00040000 | 00020000 |
| JSR indexed(PC) | `4EBB 0001 70FF` | 00040000 | 00020000 |
| MOVEM.L indexed(A0) | `4CF0 0001 0000` | 00080000 | 00040000 |
| MOVEM.W indexed(PC) | `4CBB 0001 0001` | 00080000 | 00040000 |
| MOVEM.L indexed(PC) | `4CFB 0001 0001` | 00080000 | 00040000 |

The [routine](debug-faults.S) sets A0 to scratch +101 and D0 to zero.
It reads the saved longword at SP+10 in the [68000 frame](https://www.nxp.com/docs/en/reference-manual/MC68000UM.pdf#page=102).
It restores the original stack, vector and SR without using the faulting
PC for recovery. The saved PC is measured relative to scratch +42.
Do not substitute arbitrary opcodes. The handler relies on D1 and A1
and the slot has a fixed length.

## Validation

The [case list](fault-cases.txt) gives name, six bytes, MAME prediction
and Moira prediction. All 14 variants passed with the local AS3000 3.01
MAME DebugTool dialog and the pinned Moira library. The three original
controls also passed in MAME. The [hardware readback](batch.md#hardware-readback)
matched Moira in all 14 cases.

Run from the workspace root with the [same local dependencies](debugtool.md).

```sh
bash alphasmart-emu/tests/m68000/semantic/check-debugtool.sh
bash alphasmart-emu/tests/m68000/semantic/check-faults.sh betawise/toolchain/build/moira/96ed6430789d67e9fbafbb1b
```

## Did the call push a return address?

The original batch measured saved PC and A0, then restored SP without
recording its depth. The [call probe](debug-calls.S) measures the stack
depth on entry to vector 3 for JSR 1(PC) and BSR.S +1. Both targets
are odd. If the stack grew by 18 bytes, the probe also verifies that
the extra longword is the correct return address.

Follow the [installation precautions](#install-once). This is a complete
replacement. Enter all 114 bytes at `0x0+`, verify the copy, then call
`0x0+` once with no arguments. Do not use the batch entry point.

```text
40C1 70FE 0801 000D
6758 007C 0700 2F38
000C 224F 41FA 0016
21C8 000C 70FD B1F8
000C 6636 7000 4EBA
0001 602C 2049 91CF
3008 0C6F 4EBA 0006
660E 41FA FFEE 6124
2E49 4840 6101 6010
0C6F 6101 0006 6608
41FA FFF4 610E 6002
70FF 2E49 21DF 000C
46C1 4E75 0C40 0012
66F8 B1EF 0012 66E8
4E75
```

The high word is the JSR depth and the low word is the BSR depth.
Moira and MAME AS3000 both returned **000E0012**. JSR stacked the
14-byte frame alone and BSR also pushed a four-byte return address.
This agrees with the [68000 prefetch tables](https://pasti.fxatari.com/68kdocs/68kPrefetch.html).
No physical device measurement of this probe has been recorded.
FFFFFFFF indicates unexpected execution, an unrecognized stacked opcode
or a bad return address. FFFFFFFE and FFFFFFFD have the meanings above.

Run the Moira check under [Validation](#validation) and use
`bash alphasmart-emu/tests/m68000/semantic/check-debugtool.sh calls`
for MAME AS3000. Both check restoration of the address-error vector.
