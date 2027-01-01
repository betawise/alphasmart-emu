"""Check packed-decimal results and X/Z/C for valid decimal operands."""


def bus_byte(transaction):
    return transaction[5] >> 8 if transaction[6] else transaction[5] & 255


def decimal_value(byte):
    return 10 * (byte >> 4) + (byte & 15)


def check_decimal(test, family, opcode):
    initial = test["initial"]
    final = test["final"]
    memory = opcode & 0x38 if family == "NBCD" else opcode & 8
    if memory:
        operands = [
            bus_byte(event)
            for event in test["transactions"]
            if event[0] == "r" and event[4] == ".b"
        ]
        write, = [event for event in test["transactions"] if event[0] == "w"]
        address = write[3] | write[7]
        result = dict(final["ram"])[address]
    else:
        source = f"d{opcode & 7}"
        target = source if family == "NBCD" else f"d{(opcode >> 9) & 7}"
        operands = [initial[source] & 255]
        if family != "NBCD":
            operands.append(initial[target] & 255)
        result = final[target] & 255
    if any(byte >> 4 > 9 or byte & 15 > 9 for byte in operands):
        return "invalid"
    extend = (initial["sr"] >> 4) & 1
    amount = decimal_value(operands[0]) + extend
    destination = 0 if family == "NBCD" else decimal_value(operands[1])
    total = destination + amount if family == "ABCD" else destination - amount
    flags = 0x11 if total < 0 or total >= 100 else 0
    if total % 100 == 0:
        flags |= initial["sr"] & 4
    tens, units = divmod(total % 100, 10)
    if result != 16 * tens + units or final["sr"] & 0x15 != flags:
        raise ValueError(test["name"])
    return "valid"
