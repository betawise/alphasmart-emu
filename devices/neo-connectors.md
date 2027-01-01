# AlphaSmart Neo keyboard and LCD bench map

This is a processor-side map for a Neo with a 144-lead MC68VZ328PV.
No ribbon contact has a continuity-verified signal assignment yet. Do
not use this as a cable netlist. Record the donor's PCB revision and
check Neo2 separately.

## Photographic evidence

Use the component side, rear ports at the top, ribbon mouths facing
down. Number the **photo positions** from left to right as K01–K25
and L01–L16. These labels do not imply the manufacturer's pin 1.

| Header | Visible solder tails | Likely pitch | First to last center |
|---|---:|---:|---:|
| J3 KEYBOARD, left of crystal Y1 | 25 | 1.0 mm | 24 mm |
| J6 LCD, below CPU and flash | 16 | 1.0 mm | 15 mm |

Count the metal tails in [the unplugged J3 photo](https://static.wixstatic.com/media/b54682_761ce20c1e7d4720b09f3cc532c48617~mv2.jpeg)
from [Wolfe-Price's teardown](https://badwolfedesigns.wixsite.com/michaelwolfeprice/post/the-alphasmart-neo).
In the 2048 × 1536 original, inspect J3 around x=700–920, y=650
and J6 around x=1300–1440, y=790. Adjacent tails are about 9 pixels
apart on both, roughly twice the CPU's 0.5 mm lead pitch. Confirm
pitch, tail thickness, contact face, latch clearance and pad geometry
before picking a socket. The blue stiffener is visible on the component
side in [the connected view](https://static.wixstatic.com/media/b54682_02e6ccc624794abbbc13e7efe421d597~mv2.jpeg).
See also [board labels and CPU](https://www.flickr.com/photos/83235901@N00/5347018436/),
[keyboard flex](https://www.flickr.com/photos/83235901@N00/5346409483/)
and [latch removal](https://darrengoossens.wordpress.com/2025/04/15/alphasmart-neo-keyboard-fix/).
Do not infer connections from tracks that disappear under the sockets.

## J3 keyboard

Use MC68VZ328 User's Manual, chapters 10 and 20, figures 20-1 and
20-2 (TQFP, top view). All pin numbers below are **CPU leads**.
The 2012 SmallROM scanner at 0x400694 releases rows, enables the
selected direction bit and samples active-low PDDATA at 0xFFFFF419.
The initial row latches are low. Use high impedance for unselected
rows and pull-ups on sense inputs for a replica after mapping the flex.

| Row | GPIO | CPU | PD0 | PD1 | PD2 | PD3 | PD4 | PD5 | PD6 | PD7 |
|---:|---|---:|---|---|---|---|---|---|---|---|
| | CPU lead | | 54 | 53 | 52 | 51 | 50 | 48 | 47 | 46 |
| 0 | PC7 | 56 | ] | File6 | K | I | = | 8 | comma | – |
| 1 | PC6 | 57 | – | – | – | – | Alt | – | Delete | – |
| 2 | PC5 | 60 | File7 | – | L | O | File8 | 9 | period | – |
| 3 | PC4 | 61 | [ | quote | semicolon | P | minus | 0 | – | / |
| 4 | PC3 | 62 | – | Cmd | – | Home | – | Clear file | – | Esc |
| 5 | PC2 | 63 | – | Down | – | – | – | – | End | Left |
| 6 | PC1 | 64 | – | – | – | – | Applets | – | – | Right |
| 7 | PC0 | 65 | – | – | – | – | Send | – | Find | Up |
| 8 | none | – | – | – | – | – | – | – | – | – |
| 9 | PB5 | 71 | Backspace | File5 | backslash | – | Print | Spell | Enter | Space |
| 10 | PK7 | 87 | File3 | File4 | D | E | File2 | 3 | C | – |
| 11 | PK6 | 86 | Caps | – | S | W | File1 | 2 | X | – |
| 12 | PK5 | 85 | Tab | – | A | Q | grave | 1 | Z | Ctrl |
| 13 | PK4 | 84 | T | G | F | R | 5 | 4 | V | B |
| 14 | PK3 | 83 | L Shift | – | ID 0x1A | – | – | – | R Shift | – |
| 15 | PK2 | 82 | Y | H | J | U | 6 | 7 | M | N |

The US table has 80 occupied cells including an unresolved special
at raw code 0x2E (row 14, PD2). Do not assume it is On/Off. Two
contacts beyond the 23 ordinary lines might serve a separate power
switch, duplicates or other wiring. Test On/Off independently.

### Identify the 23 lines with 22 single-key closures

Back up data first. Disconnect the flex from the board and measure
the isolated keyboard with a low-current resistance meter or breakout.
Record open and pressed resistance since a membrane may not beep.

1. Press T and G separately. The contact common to both pairs is PK4.
   The other two are PD0 and PD1. With PK4 identified, F, R, 5, 4, V
   and B give PD2 through PD7 in that order.
2. For each other row, the known PD contact identifies which endpoint
   is the column. Use K, Alt, L, semicolon, Cmd, Down, Applets and Up
   for PC7 down to PC0. Space gives PB5. D, S, A, left Shift and H
   give PK7, PK6, PK5, PK3 and PK2.
3. Check independent pairs such as Delete, Right, Ctrl and right Shift.
   Check On/Off across the two remaining contacts and against the
   matrix, including PK3–PD2. If results disagree, record the actual
   closures before applying any power. Check all keys before PCB layout.

## J6 LCD

The 16 contacts fit this **candidate** interface exactly. The count
does not prove the order, voltage, polarity at the connector or
absence of glue logic. Use the CPU leads as continuity targets.

| Candidate LCD signals | DragonBall source | CPU leads |
|---|---|---|
| DB0 through DB7, in order if wired straight | D8 through D15 | 97, 96, 95, 94, 93, 92, 91, 90 |
| Command/data | PG1/A0 | 124 |
| Right select | PB2/CSC0 | 76 |
| Left select | PB3/CSC1 | 75 |
| Read strobe | /OE | 121 |
| Write strobe | /UWE | 122 |
| Likely shared active-low reset | PF0 | 55 |
| Logic supply and return | Identify independently | unknown |

SmallROM writes CSGBC=0x0800 and CSC=0x0011 at 0x400560 and
0x400566. Chapter 6 decodes this as two 32 KiB windows starting at
0x01000000, with BSW=0. An 8-bit chip-select uses D15…D8 on **both**
even and odd cycles. Chapter 2 specifies /UWE for writes. Even
addresses select commands/status and odd addresses select RAM data.
Right is 0x01000000/1 and left is 0x01008000/1. There is no need to
assume A15 goes to the cable. The two chip selects explain the offset.

At 0x4007E0 the cold initialization path pulses PFDATA bit 0 low,
waits, raises it and waits before talking to both halves. Verify this
as a reset candidate. Look for A3 A0 C0 A6 on each select, then
F8 00 22 81, a contrast value and 2F on the left versus 28 on the
right. This suggests shared LCD bias generation. Preserve the asymmetry
until measured. Do not apply independent bias voltages to the glass.

The [ST7565R datasheet](https://focuslcds.com/wp-content/uploads/Drivers/ST7565R.pdf)
describes the compatible 8080 interface and master/slave operation.
The exact controller die and bus mode are unverified. See the
[emulator limitations](st7565/PR-description.md).

With all sources disconnected, including USB and backup power after
backup, check return against multiple VSS points and trace through
possible series resistors. Identify supply candidates at decouplers.
Then use the original board to measure voltage and power sequencing,
and passively capture reset, strobes, both selects and data on startup.
Compare the command bytes above and use known asymmetric writes to
check bit order. Never drive the ribbon while the original board drives it.

## Reproducing the firmware checks

Read private packages locally. In the August 2012 SmallROM subtract
0x400000 from the addresses above to obtain file offsets. At 0x4D7E
decode 16 big-endian records of a 32-bit direction register address,
one mask byte and one pad byte. The masks select PCDIR bits 7…0,
zero, PBDIR bit 5, then PKDIR bits 7…2. Identical 96-byte tables occur
at 0x3C8C or 0x3DBE in the four older packages checked.

In the July 2013 System 3 package the byte at file offset
0x3C37B + 16 × column + row gives the logical ID. The USB table
starts at 0x3C32A. Compare the former column by column against
MAME's neo_keyboard.h and the legends against alphasneo.cpp. The
same matrix appears in Manager 2, 2.8 and 3.2.2. The 3.4.3 Finnish
package at 0x3C69A exchanges IDs 0x15 and 0x40 at row 9, PD2 and
PD6. This is a firmware difference, not evidence of changed traces.
