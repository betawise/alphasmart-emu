"""MC68000 programmer-visible state and addressing, independent of test output."""

from alu import Arithmetic, mask, signed

BUS = 0xFFFFFF
LONG = 0xFFFFFFFF
SUPERVISOR = 0x2000
SR_MASK = 0xA71F


class AlignmentFault(Exception):
    def __init__(self, address, function, writing):
        self.address = address & LONG
        self.function = function
        self.writing = writing


class Machine(Arithmetic):
    def __init__(self, initial):
        self.registers = {name: initial[name] for name in REGISTER_NAMES}
        self.memory = dict(initial["ram"])
        self.start = (initial["pc"] - 4) & LONG
        self.pc = self.start
        self.sr = initial["sr"]
        self.undefined = 0
        self.vector = 0
        self.saved_sr = None
        self.cursor = None
        self.special = set()
        self.pending = {}
        self.invalid_target = None
        self.stopped = False
        self.fault = None
        self.frame = None
        self.writes = set()

    def register(self, number):
        if number == 15:
            return "ssp" if self.sr & SUPERVISOR else "usp"
        return REGISTER_NAMES[number]

    def access(self, address, width, writing=False, program=False):
        if width > 1 and address & 1:
            function = 2 if program else 1
            if self.sr & SUPERVISOR:
                function |= 4
            raise AlignmentFault(address, function, writing)

    def read(self, location, width, program=False):
        if isinstance(location, str):
            return self.registers[location] & mask(width)
        self.access(location, width, program=program)
        value = 0
        for offset in range(width):
            address = (location + offset) & BUS
            value = (value << 8) | self.memory[address]
        return value

    def write(self, location, width, value):
        if isinstance(location, str):
            preserved = self.registers[location] & ~mask(width)
            self.registers[location] = preserved | (value & mask(width))
            return
        self.access(location, width, writing=True)
        for offset in range(width):
            address = (location + offset) & BUS
            self.memory[address] = (value >> (8 * (width - offset - 1))) & 255
            self.writes.add(address)

    def fetch(self, width=2):
        value = self.read(self.pc, width, program=True)
        self.pc = (self.pc + width) & LONG
        return value

    def adjust(self, register, delta):
        self.write(register, 4, self.registers[register] + delta)

    def push(self, value, width=4):
        stack = self.register(15)
        self.adjust(stack, -width)
        self.write(self.registers[stack], width, value)

    def pop(self, width=4):
        stack = self.register(15)
        value = self.read(self.registers[stack], width)
        self.adjust(stack, width)
        return value

    def indexed(self, base):
        extension = self.fetch()
        if extension & 0x600:
            self.special.add("ignored scale")
        if extension & 0x100:
            self.special.add("index bit 8")
        index = self.register(extension >> 12)
        value = self.registers[index]
        if not extension & 0x800:
            value = signed(value, 2)
        return (base + value + signed(extension, 1)) & LONG

    def location(self, tag, width):
        if tag == "adr16":
            return signed(self.fetch(), 2) & LONG
        if tag == "adr32":
            return self.fetch(4)
        if tag == "dpc":
            return (self.pc + signed(self.fetch(), 2)) & LONG
        if tag == "dpci":
            return self.indexed(self.pc)
        field = self.opcode >> 9 if tag.endswith("d") else self.opcode
        number = field & 7
        mode = tag[:-1]
        if mode == "d":
            return self.register(number)
        register = self.register(number + 8)
        address = self.registers[register]
        stride = 2 if width == 1 and number == 7 else width
        if mode == "a":
            return register
        if mode == "ai":
            return address
        if mode in {"aip", "pai"}:
            self.pending[register] = address
        if mode == "aip":
            self.adjust(register, stride)
            return address
        if mode == "pai":
            self.adjust(register, -stride)
            return self.registers[register]
        if mode == "da":
            return (address + signed(self.fetch(), 2)) & LONG
        if mode == "dai":
            return self.indexed(address)
        raise ValueError(tag)

    def operand(self, tag, width):
        if tag == "imm3":
            return ((self.opcode >> 9) & 7) or 8
        if tag == "imm8o":
            return signed(self.opcode, 1)
        if tag.startswith("imm") or tag == "i16u":
            immediate = self.fetch(max(width, 2))
            if tag == "imm8" and self.opcode & 0xFF00 == 0x0800 and immediate > 255:
                self.special.add("static bit extension high byte")
            return immediate & mask(width)
        if tag == "sr":
            return self.sr
        if tag == "usp":
            return self.registers["usp"]
        return self.read(self.location(tag, width), width, tag in {"dpc", "dpci"})

    def jump(self, target):
        self.access(target, 2, program=True)
        self.pc = target & LONG

    def exception(self, vector):
        # MC68000UM §6, original 6-byte frame, or 14 bytes for address error.
        self.saved_sr = self.sr
        self.cursor = self.pc
        self.vector = vector
        self.sr = (self.saved_sr | SUPERVISOR) & ~0x8000
        self.push(self.start if vector in (4, 8, 10, 11) else self.pc)
        self.push(self.saved_sr, 2)
        self.frame = self.registers["ssp"]
        if self.fault:
            self.push(self.opcode, 2)
            self.push(self.fault.address)
            status = self.fault.function | (0 if self.fault.writing else 16)
            self.push(status, 2)
        self.pc = self.read(vector * 4, 4)


REGISTER_NAMES = tuple(
    [f"d{i}" for i in range(8)] + [f"a{i}" for i in range(7)] + ["usp", "ssp"]
)
