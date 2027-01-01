# Run 14 address-error probes in one DebugTool call

These are the [14 representative cases](faults.md) for the 6,030
writeback and saved-PC differences. Back up documents, disconnect USB
and reserve all 256 scratch bytes. This supervisor code temporarily
replaces vector 3. A typo can reset the device or lose data. **Keep
the trailing +** on every address to select scratch RAM.

## Install

In the hex pane use **Ctrl+G**. The prompt supplies the 0x prefix.
Check that the scratch base is even. Enter hex digits without spaces.
If the 84-byte [single probe](faults.md) is already installed, skip
the first block. Any previous test at 0x2A+ will be overwritten.
The original 64-byte [marker probe](debugtool.md) needs both blocks.

At `0x0+` enter these 84 bytes.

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

At `0x54+` enter these 138 bytes.

```text
48E7 2030 45FA 0030
47FA 0082 740D 6004
0000 0000 41FA FFC0
20DA 309A 618E 4A80
6B0E 4840 16C0 4840
16C0 51CA FFE8 700E
4CDF 0C04 4E75 4A58
4E71 70FF 51C8 0001
70FF 4EA8 0000 70FF
4CB0 0001 0000 4258
4E71 70FF D158 4E71
70FF 0658 0001 70FF
3018 4E71 70FF 4EB0
0000 70FF 4EBA 0001
70FF 4EBB 0001 70FF
4CF0 0001 0000 4CBB
0001 0001 4CFB 0001
0001
```

## Run and read back

1. Verify the bytes before calling. In **Ctrl+I** clear the default
   `!`, enter `0x54+` as the function, leave arguments empty and select
   **Call** once. The entry at `0x0+` runs only the current slot.
2. Expect `0000000E` for 14 completed iterations. Stop on a reset or
   any other return and discard partial or stale results. FFFFFFFE means
   user mode, FFFFFFFD means vector readback failed and FFFFFFFF means
   a short test fell through. Six-byte MOVEM has no fallback word.
   Completion alone cannot prove that each instruction faulted.
3. Dismiss the return value. Use **Ctrl+G** to read **16 bytes** from
   `0xE0+` and **12 bytes** from `0xF0+`. Start at the selected byte,
   even mid-row. Ignore FC through FF. Record both groups and the device
   and OS version before leaving DebugTool. A repeat call replaces results.

Each word holds the low byte of (stacked PC minus opcode address)
followed by the low byte of (final A0 minus initial A0), both in bytes.
For example, 0202 means PC advanced two bytes and A0 advanced two.
Use the individual probe for wider deltas if a result is unexpected.

| Start | Tests in order |
|---|---|
| E0 | TST.W, DBF, JSR d16(A0), MOVEM.W indexed(A0), CLR.W, ADD.W, ADDI.W, MOVE.W |
| F0 | JSR indexed(A0), JSR d16(PC), JSR indexed(PC), MOVEM.L indexed(A0), MOVEM.W indexed(PC), MOVEM.L indexed(PC) |

## Hardware readback

The owner reported these 14 words, assumed to be from the same AS3000
as the earlier marker test. The batch device and OS were not restated.

```text
E0  0200 0200 0200 0400 0200 0200 0400 0200
F0  0200 0200 0200 0400 0400 0400
```

All 14 match Moira. A0 stayed unchanged in all five word postincrement
tests. The saved PC was opcode +2 for DBF and all four JSR forms and
opcode +4 for all four indexed MOVEM loads. The trailing 0000 falls
outside the results. These cases sample the disputed behaviors and do
not establish results for every random input or for Neo.

## Emulator results

| Source | E0 through EF | F0 through FB |
|---|---|---|
| MAME AS3000, agrees with SingleStepTests predictions | `0202 0400 0400 0800 0202 0202 0402 0202` | `0400 0400 0400 0800 0800 0800` |
| Moira | `0200 0200 0200 0400 0200 0200 0400 0200` | `0200 0200 0200 0400 0400 0400` |

The [wrapper](debug-batch.S) skips the odd operand at 0x65 and copies
each six-byte test into the single probe before calling it. The last
instruction table byte is at DD. The [validation commands](faults.md#validation)
check the batch too. MAME loads assembled bytes into scratch, then uses
the AS3000 DebugTool dialog and checks both display selections. Moira
checks the table against the [case list](fault-cases.txt), counts 14
address errors and verifies recovery with a synthetic caller. Neither
run measures a physical device.
