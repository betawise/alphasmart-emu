"""Integer operations from M68000PM sections 2 and 4, widths in bytes."""

CARRY = 1
OVERFLOW = 2
ZERO = 4
NEGATIVE = 8
EXTEND = 16
CCR = 31
SHIFTS = {"asl", "asr", "lsl", "lsr", "rol", "ror", "roxl", "roxr"}


def mask(width):
    return (1 << (8 * width)) - 1


def signed(value, width):
    sign = 1 << (8 * width - 1)
    return ((value & mask(width)) ^ sign) - sign


def condition(number, status):
    carry = bool(status & CARRY)
    zero = bool(status & ZERO)
    negative = bool(status & NEGATIVE)
    overflow = bool(status & OVERFLOW)
    predicates = (
        True,
        not (carry or zero),
        not carry,
        not zero,
        not overflow,
        not negative,
        negative == overflow,
        negative == overflow and not zero,
    )
    return predicates[number >> 1] != bool(number & 1)


class Arithmetic:
    def flags(self, bits, value):
        self.sr = (self.sr & ~bits) | (value & bits)

    def result_flags(self, value, width, sticky=False):
        result = value & mask(width)
        flags = NEGATIVE if signed(result, width) < 0 else 0
        if result == 0 and (not sticky or self.sr & ZERO):
            flags |= ZERO
        self.flags(NEGATIVE | ZERO | OVERFLOW | CARRY, flags)
        return result

    def arithmetic(self, operation, destination, source, width):
        subtract = operation.startswith(("sub", "cmp", "neg"))
        extended = operation in {"addx", "subx", "negx"}
        extra = int(extended and bool(self.sr & EXTEND))
        direction = -1 if subtract else 1
        unsigned_total = (destination & mask(width)) + direction * (
            (source & mask(width)) + extra
        )
        signed_total = signed(destination, width) + direction * (
            signed(source, width) + extra
        )
        result = self.result_flags(unsigned_total, width, extended)
        carry = not 0 <= unsigned_total <= mask(width)
        if signed_total != signed(result, width):
            self.sr |= OVERFLOW
        if carry:
            self.sr |= CARRY
        if not operation.startswith("cmp"):
            self.flags(EXTEND, EXTEND if carry else 0)
        return result

    def decimal(self, operation, destination, source):
        # For nondecimal inputs keep a diagnostic projection, never a verdict.
        def decode(byte):
            high, low = divmod(byte, 16)
            if max(high, low) > 9:
                self.special.add("nondecimal input")
            return high * 10 + low

        amount = decode(source) + int(bool(self.sr & EXTEND))
        total = decode(destination) + (amount if operation == "abcd" else -amount)
        self.undefined |= NEGATIVE | OVERFLOW
        self.flags(CARRY | EXTEND, 0 if 0 <= total < 100 else CARRY | EXTEND)
        if total % 100:
            self.flags(ZERO, 0)
        tens, units = divmod(total % 100, 10)
        return tens * 16 + units

    def shift(self, operation, value, count, width):
        left = operation.endswith("l")
        sign = 1 << (width * 8 - 1)
        extend = bool(self.sr & EXTEND)
        carry = extend if operation.startswith("rox") else False
        overflow = False
        for _ in range(count):
            previous = value
            carry = bool(value & (sign if left else 1))
            incoming = False
            if operation.startswith("rox"):
                incoming = extend
            elif operation.startswith("ro"):
                incoming = carry
            elif operation == "asr":
                incoming = bool(value & sign)
            if left:
                value = ((value << 1) & mask(width)) | int(incoming)
            else:
                value = (value >> 1) | (sign if incoming else 0)
            if operation == "asl" and (previous ^ value) & sign:
                overflow = True
            if operation not in {"rol", "ror"}:
                extend = carry
        self.result_flags(value, width)
        self.flags(EXTEND, EXTEND if extend else 0)
        if carry:
            self.sr |= CARRY
        if overflow:
            self.sr |= OVERFLOW
        return value

    def divide(self, operation, dividend, divisor):
        self.flags(CARRY, 0)
        if divisor == 0:
            self.undefined |= NEGATIVE | ZERO | OVERFLOW
            self.exception(5)
            return dividend
        if operation == "divs":
            dividend = signed(dividend, 4)
            divisor = signed(divisor, 2)
        quotient = abs(dividend) // abs(divisor)
        if (dividend < 0) != (divisor < 0):
            quotient = -quotient
        minimum = -32768 if operation == "divs" else 0
        if not minimum <= quotient <= minimum + 65535:
            self.undefined |= NEGATIVE | ZERO
            self.sr |= OVERFLOW
            return dividend
        remainder = dividend - quotient * divisor
        self.result_flags(quotient, 2)
        return (remainder << 16) | (quotient & 0xFFFF)
