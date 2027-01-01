"""Execute one original MC68000 instruction using the manual's form table."""

from alu import CCR, NEGATIVE, SHIFTS, ZERO, condition, signed
from machine import AlignmentFault, BUS, LONG, Machine, SR_MASK, SUPERVISOR
from manual import build_reference

FORMS = build_reference()
WIDTH = {"b": 1, "w": 2, "l": 4, "": 0}
PRIVILEGED = {"reset", "stop", "rte"}
LOGIC = {"and": int.__and__, "or": int.__or__, "eor": int.__xor__}


class Processor(Machine):
    def step(self):
        self.opcode = self.fetch()
        form = FORMS.get(self.opcode)
        if not form:
            self.exception({10: 10, 15: 11}.get(self.opcode >> 12, 4))
            return
        operation = form.instruction.split(".")[0]
        privileged = (
            operation in PRIVILEGED or form.second == "sr" or form.row == "MOVE USP"
        )
        if privileged and not self.sr & SUPERVISOR:
            self.exception(8)
            return
        try:
            self.execute(form, operation, WIDTH[form.size])
        except AlignmentFault as fault:
            self.fault = fault
            self.exception(3)

    def execute(self, form, operation, width):
        first = form.first
        second = form.second
        if form.row in {"DBcc", "Bcc", "BRA", "BSR", "Scc"}:
            self.conditional(form.row)
        elif operation in {"nop", "reset"}:
            return
        elif operation == "illegal":
            self.exception(4)
        elif operation == "trap":
            self.exception(32 + (self.opcode & 15))
        elif operation == "trapv":
            if self.sr & 2:
                self.exception(7)
        elif operation == "stop":
            self.sr = self.fetch() & SR_MASK
            self.stopped = True
        elif operation in {"rte", "rtr", "rts"}:
            status = self.sr
            if operation != "rts":
                stacked = self.pop(2)
                if operation == "rte":
                    status = stacked & SR_MASK
                else:
                    status = (status & ~CCR) | (stacked & CCR)
            target = self.pop()
            self.sr = status
            self.jump(target)
        elif operation in {"link", "unlk"}:
            self.stack_frame(operation)
        elif operation in {"lea", "pea", "jsr", "jmp"}:
            address = self.location(first, 4)
            if operation == "lea":
                self.write(self.location(second, 4), 4, address)
            elif operation == "pea":
                self.push(address)
            else:
                self.access(address, 2, program=True)
                if operation == "jsr":
                    self.push(self.pc)
                self.jump(address)
        elif operation == "movem":
            self.multiple(form, width)
        elif operation == "movep":
            self.peripheral(first, width)
        elif operation == "exg":
            left = self.location(first, 4)
            right = self.location(second, 4)
            saved = self.read(left, 4)
            self.write(left, 4, self.read(right, 4))
            self.write(right, 4, saved)
        elif second in {"ccr", "sr", "usp"} or first in {"sr", "usp"}:
            self.status_operation(form, operation, width)
        elif operation in {"move", "moveq", "movea", "adda", "suba", "cmpa"}:
            source = self.operand(first, width)
            target = self.location(second, width)
            if operation in {"move", "moveq"}:
                self.write(target, width, self.result_flags(source, width))
            else:
                value = signed(source, width)
                if operation == "cmpa":
                    self.arithmetic(operation, self.read(target, 4), value, 4)
                else:
                    if operation == "adda":
                        value += self.read(target, 4)
                    if operation == "suba":
                        value = self.read(target, 4) - value
                    self.write(target, 4, value)
        elif operation in {"chk", "muls", "mulu", "divs", "divu"}:
            self.word_operation(operation, first)
        elif operation in {"btst", "bchg", "bset", "bclr"}:
            self.bit_operation(operation, form, width)
        elif operation in SHIFTS:
            if second == "-":
                count = 1
                target = self.location(first, width)
            else:
                count = self.operand(first, 4) & 63
                target = self.location(second, width)
            original = self.read(target, width)
            self.write(target, width, self.shift(operation, original, count, width))
        elif second == "-":
            self.unary(operation, first, width)
        else:
            self.binary(operation, form, width)

    def conditional(self, row):
        passed = condition((self.opcode >> 8) & 15, self.sr)
        if row == "Scc":
            target = self.location(FORMS[self.opcode].first, 1)
            self.write(target, 1, 255 if passed else 0)
            return
        base = self.pc
        if row == "DBcc" or not self.opcode & 255:
            displacement = signed(self.fetch(), 2)
        else:
            displacement = signed(self.opcode, 1)
        target = (base + displacement) & LONG
        if row == "DBcc":
            if not passed:
                register = self.register(self.opcode & 7)
                self.pending[register] = self.registers[register]
                counter = (self.read(register, 2) - 1) & 0xFFFF
                self.write(register, 2, counter)
                if counter != 0xFFFF:
                    self.jump(target)
        elif row == "BSR":
            self.push(self.pc)
            self.jump(target)
        elif passed:
            self.jump(target)

    def stack_frame(self, operation):
        register = self.register(8 + (self.opcode & 7))
        stack = self.register(15)
        if register == stack:
            self.special.add("frame register is A7")
        if operation == "link":
            displacement = signed(self.fetch(), 2)
            self.push(self.registers[register])
            self.registers[register] = self.registers[stack]
            self.adjust(stack, displacement)
        else:
            # Defer SP writeback until the frame read succeeds. Fault-time
            # writeback is tracked separately from completed instructions.
            address = self.registers[register]
            restored = self.read(address, 4)
            self.registers[stack] = (address + 4) & LONG
            self.registers[register] = restored

    def multiple(self, form, width):
        selection = self.fetch()
        loading = form.second == "list"
        tag = form.first if loading else form.second
        base = self.register(8 + (self.opcode & 7))
        reverse = tag == "pais"
        update = reverse or tag == "aips"
        address = self.registers[base] if update else self.location(tag, width)
        if not selection:
            self.special.add("empty MOVEM mask")
        for bit in range(16):
            if not selection & (1 << bit):
                continue
            register = self.register(15 - bit if reverse else bit)
            if reverse:
                address -= width
            if loading:
                value = self.read(address, width, tag in {"dpci", "dpc"})
                self.write(register, 4, signed(value, width))
            else:
                self.write(address, width, self.registers[register])
            if not reverse:
                address += width
        if update:
            self.write(base, 4, address)

    def peripheral(self, first, width):
        address = self.location("das", width)
        register = self.location("dd", width)
        if first == "dd":
            value = self.read(register, width)
            for index in range(width):
                self.write(address + 2 * index, 1, value >> (8 * (width - index - 1)))
        else:
            value = 0
            for index in range(width):
                value = (value << 8) | self.read(address + 2 * index, 1)
            self.write(register, width, value)

    def status_operation(self, form, operation, width):
        source = self.operand(form.first, width)
        if form.second == "usp":
            self.registers["usp"] = source
        elif form.second in {"ccr", "sr"}:
            if operation != "move":
                source = LOGIC[operation[:-1]](self.sr, source)
            self.flags(CCR if form.second == "ccr" else SR_MASK, source)
        else:
            target = self.location(form.second, width)
            if form.first == "sr" and isinstance(target, int):
                # M68000PM, MOVE from SR, note on the destination read.
                self.read(target, width)
            self.write(target, width, source)

    def word_operation(self, operation, first):
        source = self.operand(first, 2)
        target = self.location("dd", 4)
        value = self.registers[target]
        if operation == "chk":
            tested = signed(value, 2)
            self.undefined |= 7
            if tested < 0 or tested > signed(source, 2):
                self.flags(NEGATIVE, NEGATIVE if tested < 0 else 0)
                self.exception(6)
            else:
                self.undefined |= NEGATIVE
        elif operation.startswith("mul"):
            if operation == "muls":
                product = signed(value, 2) * signed(source, 2)
            else:
                product = (value & 0xFFFF) * source
            self.registers[target] = self.result_flags(product, 4)
        else:
            self.write(target, 4, self.divide(operation, value, source))

    def bit_operation(self, operation, form, width):
        number = self.operand(form.first, 1 if form.first == "imm8" else 4)
        bit = 1 << (number % (width * 8))
        if operation == "btst":
            value = self.operand(form.second, width)
        else:
            target = self.location(form.second, width)
            value = self.read(target, width)
            if operation == "bclr":
                result = value & ~bit
            elif operation == "bset":
                result = value | bit
            else:
                result = value ^ bit
            self.write(target, width, result)
        self.flags(ZERO, 0 if value & bit else ZERO)

    def unary(self, operation, first, width):
        if operation == "swap":
            width = 4
        target = self.location(first, width)
        value = self.read(target, width)
        if operation == "tst":
            self.result_flags(value, width)
            return
        if operation == "tas":
            self.result_flags(value, width)
            result = value | 128
        elif operation == "ext":
            result = self.result_flags(signed(value, width // 2), width)
        elif operation == "swap":
            result = self.result_flags((value << 16) | (value >> 16), 4)
        elif operation == "not":
            result = self.result_flags(~value, width)
        elif operation == "clr":
            result = self.result_flags(0, width)
        elif operation in {"neg", "negx"}:
            result = self.arithmetic(operation, 0, value, width)
        elif operation == "nbcd":
            result = self.decimal(operation, 0, value)
            if "nondecimal input" in self.special:
                self.invalid_target = target if isinstance(target, str) else target & BUS
        else:
            raise ValueError(operation)
        self.write(target, width, result)

    def binary(self, operation, form, width):
        source = self.operand(form.first, width)
        target = self.location(form.second, width)
        if form.second == "as" and operation in {"addq", "subq"}:
            self.adjust(target, source if operation == "addq" else -source)
            return
        value = self.read(target, width)
        logic = operation.removesuffix("i")
        if logic in LOGIC:
            result = self.result_flags(LOGIC[logic](value, source), width)
        elif operation in {"abcd", "sbcd"}:
            result = self.decimal(operation, value, source)
            if "nondecimal input" in self.special:
                self.invalid_target = target if isinstance(target, str) else target & BUS
        elif operation.startswith(("add", "sub", "cmp")):
            result = self.arithmetic(operation, value, source, width)
            if operation.startswith("cmp"):
                return
        else:
            raise ValueError(operation)
        self.write(target, width, result)
