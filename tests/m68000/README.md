# MC68000 first-word audit

Run from the AlphaSmart workspace root with Python 3 and Poppler's
`pdftotext`. The script reads the local sheet and MAME sources. It needs
neither a ROM nor a running emulator.

```sh
python3 -B alphasmart-emu/tests/m68000/compare.py \
    'Ghidra/Alphasmart Neo/M68kOpcodes-v2.3.pdf' mame
```

[manual.py](manual.py) enumerates the MC68000 forms by hand from Motorola's
[1992 M68000 Family Programmer's Reference Manual](https://www.nxp.com/docs/en/reference-manual/M68000PM.pdf),
Table A-3 and sections 2, 4 and 6. Family-wide entries need their CPU
footnotes. For example, CMPI excludes PC-relative destinations, TST uses
data alterable modes, and branch displacement $FF is a byte on this CPU.
BTST with a register bit number permits an immediate destination, while
the immediate bit-number form excludes it (pp. 4-62–63). MOVEM has
different mode sets for reads and writes (pp. 4-129–130).

[compare.py](compare.py) extracts both opcode columns of GoldenCrystal
v2.3 and checks the EA, size and condition legends. For each manual form
it checks the corresponding row's fixed bits and size. In reverse it
checks that every wildcard varies over the legal encodings of that row.
The sheet lists general modes without per-instruction permissions.
The manual supplies those restrictions, including the direction, size
and valid combinations of both operands. The raw sheet cannot independently
decide legality. The script prints known annotation issues and fails on
unexpected differences.

The MAME input is the microcoded core under `src/devices/cpu/m68000`,
checked at `afe1db66d7de947fa6f441c6c41db48b78a8abfe`. The script resolves
the states in `m68000-decode.cpp` against `m68000.lst`, checks the masks,
and follows `m68000.cpp` first-match priority for the 16 zero-displacement
branches. It compares each instruction and both operand tags, including
size suffixes where supplied. Fixed widths implicit in a handler name
are not a second measurement of operand width. The immediate CCR tag
`imm8` describes significant data within a word.

## Findings

All 88 fixed-bit templates agree. Raw masks match 54,071 words, including
8,255 unassigned words. They overlap on 12,002 ordinary words. With the
manual rules, all 65,536 classifications match MAME.

| Classification | Words |
| --- | ---: |
| Ordinary instructions | 45,815 |
| Explicit ILLEGAL ($4AFC) | 1 |
| Unassigned, illegal-instruction handler | 11,528 |
| Line A | 4,096 |
| Line F | 4,096 |

MAME lists $4AFC explicitly and implements it via the default illegal
state. This accounts for the difference between the named and ordinary
counts. Privileged instructions are legal encodings.

* MOVE to CCR has 53 encodings. The sheet says byte. The source is a
  word whose low byte supplies the CCR (pp. 4-123–124). MAME's
  `move_ais_ccr_df` in `m68000-sdf.cpp` reads a word and checks alignment.
* The memory AS, LS, ROX and RO rows list byte, word and long. Each
  covers 84 word-only encodings, 336 in total (pp. 4-21, 4-113, 4-160,
  4-163). The register forms allow all three sizes.
* The four dynamic bit rows repeat the static rows' B/N data marking.
  Across 1,624 encodings the bit number comes from Dn. Never infer an
  extra bit-number word from that marking. The EA can still need its
  own extension (pp. 4-27–29, 4-62–63). This is an annotation ambiguity.

The comparison is static. It does not test extension-word contents,
exception delivery, execution semantics, timing, or DragonBall-specific
behavior. No other CPU core or SingleStepTests vectors are used.

## CPU comparison

Use the [local checkout audit](local.md) for QEMU and Unicorn development.
The original archive-based results use a different Unicorn revision.

The [four-core comparison](cores.md) uses the same [manual rules](manual.py)
without the PDF or MAME at runtime. Both audits run deterministically without
AI. Run the unit tests from the workspace root with
`python3 -B -m unittest discover -s alphasmart-emu/tests/m68000`.

The [execution audit](singlestep/README.md) runs all SingleStepTests v1 cases
against the same four cores and checks selected rules independently.

The [independent semantic reference](semantic/README.md) executes the
manual's forms directly and compares the results with SingleStepTests,
separating defined state, undefined flags and compatibility observations.
