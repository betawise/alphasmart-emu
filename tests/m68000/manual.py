"""MC68000 first words from Motorola M68000PM (1992), §§2, 4, 6 and Table A-3.

Generate legal forms without reading either the sheet or an emulator. Operand
tags use the microcoded core's notation for direct comparison. The suffix s
means bits 2:0 and d means bits 11:9, irrespective of transfer direction.
"""

from typing import NamedTuple


class Form(NamedTuple):
    row: str
    size: str
    instruction: str
    first: str
    second: str


IMMEDIATE = dict(b="imm8", w="imm16", l="imm32")
CONDITIONS = "t f hi ls cc cs ne eq vc vs pl mi ge lt gt le".split()
DREG = set(range(8))
AREG = set(range(8, 16))
MEMORY_WRITE = set(range(16, 58))
DATA_WRITE = MEMORY_WRITE | DREG
CONTROL = set(range(16, 24)) | set(range(40, 60))
DATA_MODES = DATA_WRITE | {58, 59, 60}
ALL_MODES = DATA_MODES | AREG
REGISTER_MODES = ("d", "a", "ai", "aip", "pai", "da", "dai")
EXTENDED_MODES = ("adr16", "adr32", "dpc", "dpci")


def operand_tag(ea, size, field="s"):
    """Convert a six-bit effective address to the corresponding operand tag."""
    if ea < 56:
        return REGISTER_MODES[ea >> 3] + field
    if ea == 60:
        return IMMEDIATE[size]
    return EXTENDED_MODES[ea - 56]


class InstructionTable:
    """Build mutually exclusive sets of legal forms, grouped by encoding."""

    def __init__(self):
        self.forms = {}

    def add_form(self, word, instruction, size="", first="-", second="-", row=None):
        if word in self.forms:
            raise ValueError(f"Manual overlap {word:04x}: {self.forms[word]} vs {instruction}")
        if row is None:
            row = instruction.split(".")[0].upper()
        self.forms[word] = Form(row, size, instruction, first, second)

    def add_immediate_operations(self):
        # Immediate instructions. MC68000 CMPI excludes both PC-relative modes.
        for base, name in [
            (0, "ori"),
            (0x200, "andi"),
            (0x400, "subi"),
            (0x600, "addi"),
            (0xA00, "eori"),
            (0xC00, "cmpi"),
        ]:
            for code, size in enumerate("bwl"):
                for ea in DATA_WRITE:
                    self.add_form(
                        base | code << 6 | ea,
                        name + "." + size,
                        size,
                        IMMEDIATE[size],
                        operand_tag(ea, size),
                    )
            if name in ("ori", "andi", "eori"):
                self.add_form(base | 60, name, "b", "imm8", "ccr", name.upper() + " to CCR")
                self.add_form(base | 124, name, "w", "i16u", "sr", name.upper() + " to SR")

    def add_bit_operations(self):
        # BTST permits an immediate destination only for a register bit number.
        for index, name in enumerate(("btst", "bchg", "bclr", "bset")):
            for number in range(9):
                static = number == 8
                base = 0x800 if static else 0x100 | number << 9
                modes = DATA_WRITE
                if name == "btst":
                    modes = DATA_MODES - {60} if static else DATA_MODES
                for ea in modes:
                    size = "l" if ea in DREG else "b"
                    target = "imm" if ea == 60 else operand_tag(ea, size)
                    self.add_form(
                        base | index << 6 | ea,
                        name,
                        size,
                        "imm8" if static else "dd",
                        target,
                        name.upper() + (" static" if static else " dynamic"),
                    )

    def add_moves(self):
        # MOVE destination has the register and mode fields reversed.
        for prefix, size in [(0x1000, "b"), (0x2000, "l"), (0x3000, "w")]:
            modes = DATA_MODES if size == "b" else ALL_MODES
            for source in modes:
                for destination in modes & (DATA_WRITE | AREG):
                    word = prefix | (destination & 7) << 9 | (destination >> 3) << 6 | source
                    name = "movea" if destination in AREG else "move"
                    self.add_form(
                        word,
                        name + "." + size,
                        size,
                        operand_tag(source, size),
                        operand_tag(destination, size, "d"),
                    )

    def add_unary_and_status_operations(self):
        for base, name in [
            (0x4000, "negx"),
            (0x4200, "clr"),
            (0x4400, "neg"),
            (0x4600, "not"),
            (0x4A00, "tst"),
        ]:
            for code, size in enumerate("bwl"):
                for ea in DATA_WRITE:
                    self.add_form(
                        base | code << 6 | ea, name + "." + size, size, operand_tag(ea, size)
                    )
        for ea in DATA_WRITE:
            self.add_form(0x40C0 | ea, "move", "w", "sr", operand_tag(ea, "w"), "MOVE from SR")
            self.add_form(0x4800 | ea, "nbcd.b", "b", operand_tag(ea, "b"))
            self.add_form(0x4AC0 | ea, "tas", "b", operand_tag(ea, "b"))
        for ea in DATA_MODES:
            # CCR consumes a word, but only its low byte is significant.
            self.add_form(0x44C0 | ea, "move", "w", operand_tag(ea, "b"), "ccr", "MOVE to CCR")
            self.add_form(
                0x46C0 | ea,
                "move",
                "w",
                "i16u" if ea == 60 else operand_tag(ea, "w"),
                "sr",
                "MOVE to SR",
            )

    def add_control_and_register_lists(self):
        for ea in CONTROL:
            self.add_form(0x4840 | ea, "pea", "l", operand_tag(ea, "l"))
            self.add_form(0x4E80 | ea, "jsr", "", operand_tag(ea, "l"))
            self.add_form(0x4EC0 | ea, "jmp", "", operand_tag(ea, "l"))
        for code, size in enumerate("wl"):
            for ea in (CONTROL & MEMORY_WRITE) | set(range(32, 40)):
                self.add_form(
                    0x4880 | code << 6 | ea,
                    "movem." + size,
                    size,
                    "listp" if ea >> 3 == 4 else "list",
                    operand_tag(ea, size),
                )
            for ea in CONTROL | set(range(24, 32)):
                self.add_form(
                    0x4C80 | code << 6 | ea, "movem." + size, size, operand_tag(ea, size), "list"
                )

    def add_register_and_system_operations(self):
        for reg in range(8):
            self.add_form(0x4840 | reg, "swap", "w", "ds")
            self.add_form(0x4880 | reg, "ext.w", "w", "ds")
            self.add_form(0x48C0 | reg, "ext.l", "l", "ds")
            self.add_form(0x4E50 | reg, "link", "w", "as", "imm16")
            self.add_form(0x4E58 | reg, "unlk", "", "as")
            self.add_form(0x4E60 | reg, "move", "l", "as", "usp", "MOVE USP")
            self.add_form(0x4E68 | reg, "move", "l", "usp", "as", "MOVE USP")
        for vector in range(16):
            self.add_form(0x4E40 | vector, "trap", "", "imm4")
        for code, name in enumerate("reset nop stop rte - rts trapv rtr".split()):
            if name != "-":
                self.add_form(0x4E70 | code, name, "", "i16u" if name == "stop" else "-")
        self.add_form(0x4AFC, "illegal")

    def add_conditional_operations(self):
        for condition, suffix in enumerate(CONDITIONS):
            for ea in DATA_WRITE:
                self.add_form(
                    0x50C0 | condition << 8 | ea, "s" + suffix, "b", operand_tag(ea, "b"), row="Scc"
                )
            for reg in range(8):
                self.add_form(
                    0x50C8 | condition << 8 | reg,
                    "dbra" if condition == 1 else "db" + suffix,
                    "w",
                    "ds",
                    "rel16",
                    "DBcc",
                )
            name = ("bra", "bsr")[condition] if condition < 2 else "b" + suffix
            for displacement in range(256):
                self.add_form(
                    0x6000 | condition << 8 | displacement,
                    name,
                    "b" if displacement else "w",
                    "rel8" if displacement else "rel16",
                    row=name.upper() if condition < 2 else "Bcc",
                )

    def add_register_sources_and_destinations(self):
        for reg in range(8):
            register_bits = reg << 9
            for data in range(256):
                self.add_form(0x7000 | register_bits | data, "moveq", "l", "imm8o", "dd")
            for ea in CONTROL:
                self.add_form(0x41C0 | register_bits | ea, "lea", "l", operand_tag(ea, "l"), "ad")
            for base, name in [
                (0x4180, "chk"),
                (0x80C0, "divu"),
                (0x81C0, "divs"),
                (0xC0C0, "mulu"),
                (0xC1C0, "muls"),
            ]:
                for ea in DATA_MODES:
                    self.add_form(
                        base | register_bits | ea, name + ".w", "w", operand_tag(ea, "w"), "dd"
                    )
            for code, size in enumerate("wl"):
                for register_number in range(8):
                    word = 0x108 | register_bits | code << 6 | register_number
                    self.add_form(word, "movep." + size, size, "das", "dd")
                    self.add_form(word | 0x80, "movep." + size, size, "dd", "das")
                for base, name in [(0x90C0, "suba"), (0xB0C0, "cmpa"), (0xD0C0, "adda")]:
                    for ea in ALL_MODES:
                        self.add_form(
                            base | register_bits | code << 8 | ea,
                            name + "." + size,
                            size,
                            operand_tag(ea, size),
                            "ad",
                        )

    def add_register_pairs(self):
        for register in range(8):
            register_bits = register << 9
            for register_number in range(8):
                pair = register_bits | register_number
                for base, name in [(0x8100, "sbcd"), (0xC100, "abcd")]:
                    self.add_form(base | pair, name, "b", "ds", "dd")
                    self.add_form(base | pair | 8, name, "b", "pais", "paid")
                self.add_form(0xC140 | pair, "exg", "l", "dd", "ds")
                self.add_form(0xC148 | pair, "exg", "l", "ad", "as")
                self.add_form(0xC188 | pair, "exg", "l", "dd", "as")

    def add_arithmetic_and_logic(self):
        for register in range(8):
            register_bits = register << 9
            for code, size in enumerate("bwl"):
                bits = register_bits | code << 6
                sources = DATA_MODES if size == "b" else ALL_MODES
                for base, name in [(0x5000, "addq"), (0x5100, "subq")]:
                    for ea in sources & (DATA_WRITE | AREG):
                        self.add_form(
                            base | bits | ea, name + "." + size, size, "imm3", operand_tag(ea, size)
                        )
                for base, name in [
                    (0x8000, "or"),
                    (0x9000, "sub"),
                    (0xB000, "cmp"),
                    (0xC000, "and"),
                    (0xD000, "add"),
                ]:
                    source_modes = DATA_MODES if name in ("or", "and") else sources
                    for ea in source_modes:
                        self.add_form(
                            base | bits | ea, name + "." + size, size, operand_tag(ea, size), "dd"
                        )
                    # Bit 8 reverses the direction. CMP shares its major opcode
                    # with EOR, whose destination can also be a data register.
                    operation = "eor" if name == "cmp" else name
                    destinations = DATA_WRITE if operation == "eor" else MEMORY_WRITE
                    for ea in destinations:
                        self.add_form(
                            base | 0x100 | bits | ea,
                            operation + "." + size,
                            size,
                            "dd",
                            operand_tag(ea, size),
                        )
                for register_number in range(8):
                    self.add_form(
                        0xB108 | bits | register_number, "cmpm." + size, size, "aips", "aipd"
                    )
                    for base, name in [(0x9100, "subx"), (0xD100, "addx")]:
                        self.add_form(
                            base | bits | register_number, name + "." + size, size, "ds", "dd"
                        )
                        self.add_form(
                            base | bits | 8 | register_number,
                            name + "." + size,
                            size,
                            "pais",
                            "paid",
                        )

    def add_shifts_and_rotates(self):
        for kind, stem in enumerate(("as", "ls", "rox", "ro")):
            for direction, suffix in enumerate("rl"):
                name = stem + suffix
                base = 0xE000 | direction << 8
                for ea in MEMORY_WRITE:
                    self.add_form(
                        base | kind << 9 | 0xC0 | ea,
                        name,
                        "w",
                        operand_tag(ea, "w"),
                        row=stem.upper() + "d memory",
                    )
                for code, size in enumerate("bwl"):
                    for count in range(8):
                        for reg in range(8):
                            word = base | count << 9 | code << 6 | kind << 3 | reg
                            for flag, source in [(0, "imm3"), (32, "dd")]:
                                self.add_form(
                                    word | flag,
                                    name + "." + size,
                                    size,
                                    source,
                                    "ds",
                                    stem.upper() + "d register",
                                )


def build_reference():
    """Return every named encoding, including the dedicated ILLEGAL word."""
    table = InstructionTable()
    table.add_immediate_operations()
    table.add_bit_operations()
    table.add_moves()
    table.add_unary_and_status_operations()
    table.add_control_and_register_lists()
    table.add_register_and_system_operations()
    table.add_conditional_operations()
    table.add_register_sources_and_destinations()
    table.add_register_pairs()
    table.add_arithmetic_and_logic()
    table.add_shifts_and_rotates()
    return table.forms
