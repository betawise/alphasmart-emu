# DragonBall address-error instruction word

This is a representative probe for the 120 SingleStepTests MOVE.W cases
with a faulty predecrement write. It distinguishes which instruction
word was captured. It does not replay the 120 original CPU states.
Record the device model, OS version and all three results. An AlphaSmart
tests its DragonBall implementation. A discrete 68000 may differ.

## Hardware observation

The owner measured **00004E71 / 00002100 / 00007055** on a physical
AlphaSmart 3000, in word/long/alternate-marker order. This supports the
prefetch interpretation for the tested word store and the original
opcode for the long store. The OS version was not recorded. Neo has
not been measured. See the [follow-up probe](faults.md) for the core
identification and the other address-error tests.

## Before running

Back up documents and save any DebugTool scratch contents. Use an idle
AS3000 or Neo running the BetaWise DebugTool, with no USB activity.
This is native supervisor code. A transcription error can cause a reset
or data loss. It temporarily masks ordinary interrupts and replaces the
address-error vector at $00000C. It does not patch flash. Do not use
this procedure with another CPU, an active debugger or a trace handler.

1. In DebugTool use **Ctrl+G**, enter `0x0+` and press Enter. The plus
   means scratch-relative. The prompt supplies `0x`. Check that the
   selected address is even and in RAM. Do not enter raw address zero.
2. In the hex pane type the following 64 bytes, starting at the selected
   nibble. Spaces and line breaks are for readability. The screen may
   start the selection partway through a row. Reserve scratch bytes
   0 through 127. Revisit `0x0+` and verify every byte before invoking.
3. Press **Ctrl+I**, edit the function field, erase the default `!` and
   enter `0x0+`. Leave arguments empty. Check that the function field
   reads `0x0+` with no leading `!`. Select **Call** and press Enter.

```text
40C1 70FE 0801 000D
6734 007C 0700 2F38
000C 224F 41FA 001C
21C8 000C 70FD B1F8
000C 6614 41FA 003F
7000 3100 4E71 70FF
6006 302F 0006 2E49
21DF 000C 46C1 4E75
```

## Interpretation and controls

| Test | Change relative to original | Faulting opcode | Following word |
|---|---|---|---|
| MOVE.W | None | 00003100 | 00004E71 |
| MOVE.L control | At `0x2A+` change 31 to 21 | 00002100 | 00004E71 |
| MOVE.W alternate marker | Restore 31 at `0x2A+`, then at `0x2C+` replace 4E71 with 7055 | 00003100 | 00007055 |

Invoke the same scratch entry after each edit. A word/long/marker sequence
of **4E71 / 2100 / 7055** supports the SingleStepTests pattern.
**3100 / 2100 / 3100** supports the literal faulting-opcode interpretation.
Keep any other result verbatim. FFFFFFFF means no address error,
FFFFFFFE means user mode, and FFFFFFFD means vector readback failed.
Stop on a failure or unexpected behavior.

[The assembly](debugtool.S) points A0 to scratch +101. The decrement
leaves an odd address within scratch for either width. The handler reads
the word at exception SP+6 and discards the frame by restoring the saved
stack pointer. This avoids depending on the stacked PC. The common exit
restores the original vector and SR before returning D0 to DebugTool.
See [MC68000UM, Figure 6-7](https://www.nxp.com/docs/en/reference-manual/MC68000UM.pdf#page=102)
and the [DragonBall VZ](https://www.nxp.com/docs/en/user-guide/MC68VZ328UM.pdf#page=153)
and [DragonBall EZ vector tables](https://www.nxp.com/docs/en/reference-manual/MC68EZ328UM.pdf#page=69).

The [AS3000 check](check-debugtool.sh) assembles the bytes with GNU m68k
binutils, loads them into disposable scratch, invokes the built applet
through its dialog and checks the return value and original vector.
It requires the local MAME build, test ROM and DebugTool artifacts.
Run from the workspace root with
`bash alphasmart-emu/tests/m68000/semantic/check-debugtool.sh`.

The local MAME AS3000 run using the 3.01 ROM returned 00004E71,
00002100 and 00007055, with the original vector restored after each call.
These are simulator checks only. The Lua harness loads the bytes directly
into applet scratch and enters `0x0+` in the function field through the
keyboard. Manual transcription into the hex pane remains a separate step.
