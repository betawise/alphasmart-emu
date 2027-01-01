"""Convert the pinned SingleStepTests binary format using its own decoder."""

import struct
import sys
from collections import Counter
from pathlib import Path

from decode import REG_ORDER, decode_test
from decimal_cases import check_decimal
from manual import build_reference


def exception_vector(transactions):
    """Identify the supervisor data reads of a 68000 vector table entry."""
    reads = [
        event[3]
        for event in transactions
        if event[0] == "r" and event[2] == 5 and event[3] < 192
    ]
    for address, following in zip(reads, reads[1:]):
        if address % 4 == 0 and following == address + 2:
            return address // 4
    return 0


def write_state(output, state, stopped):
    registers = [state[name] for name in REG_ORDER]
    if not stopped:
        registers[18] = (registers[18] - 4) & 0xFFFFFFFF
    memory = state["ram"]
    output.write(struct.pack("<20I", *registers, len(memory)))
    for address, value in memory:
        output.write(struct.pack("<IB", address, value))


def check_moveq(test, opcode):
    """MOVEQ sign-extends its byte, clears V/C, sets N/Z and preserves X."""
    initial = test["initial"]
    expected = dict(initial)
    value = opcode & 0xFF
    if value & 0x80:
        value |= 0xFFFFFF00
    expected[f"d{(opcode >> 9) & 7}"] = value
    expected["sr"] &= ~15
    if value == 0:
        expected["sr"] |= 4
    if value & 0x80000000:
        expected["sr"] |= 8
    expected["pc"] += 2
    for name in REG_ORDER:
        if expected[name] != test["final"][name]:
            raise ValueError((test["name"], name))


def check_stack_decrements(test, opcode):
    """Each byte predecrement through A7 consumes two stack bytes."""
    if not opcode & 8:
        return
    initial = test["initial"]
    stack = "ssp" if initial["sr"] & 0x2000 else "usp"
    registers = [opcode & 7, (opcode >> 9) & 7]
    expected = (initial[stack] - 2 * registers.count(7)) & 0xFFFFFFFF
    if test["final"][stack] != expected:
        raise ValueError(test["name"])


def check_prefetch(initial):
    memory = dict(initial["ram"])
    address = initial["pc"] - 4
    for word in initial["prefetch"]:
        high = memory[address & 0xFFFFFF]
        low = memory[(address + 1) & 0xFFFFFF]
        if (high << 8 | low) != word:
            raise ValueError("Input RAM disagrees with prefetch")
        address += 2


def prepare(directory):
    reference = build_reference()
    vectors = Counter()
    decimal_inputs = Counter()
    missing = Counter()
    opcodes = set()
    paths = sorted(directory.glob("*.json.bin"))
    if len(paths) != 127:
        raise ValueError("Expected all 127 v1 files")
    with open("cases.bin", "wb") as output, open("cases.txt", "w") as names:
        for path in paths:
            family = path.name.removesuffix(".json.bin")
            data = path.read_bytes()
            if struct.unpack_from("<II", data) != (0x1A3F5D71, 2500):
                raise ValueError(path)
            position = 8
            for index in range(2500):
                position, test = decode_test(data, position)
                initial = test["initial"]
                opcode = initial["prefetch"][0]
                check_prefetch(initial)
                if family == "MOVE.q":
                    check_moveq(test, opcode)
                if family in {"ADDX.b", "SUBX.b"}:
                    check_stack_decrements(test, opcode)
                opcodes.add(opcode)
                if opcode not in reference:
                    missing[family] += 1
                vector = exception_vector(test["transactions"])
                fault = any(event[0] in {"re", "we"} for event in test["transactions"])
                if fault != (vector == 3):
                    raise ValueError(test["name"])
                vectors[vector] += 1
                if family == "TRAPV" and vector != (7 if initial["sr"] & 2 else 0):
                    raise ValueError(test["name"])
                if family in {"DIVS", "DIVU"} and not vector and test["final"]["sr"] & 1:
                    raise ValueError(test["name"])
                decimal = "-"
                if family in {"ABCD", "SBCD", "NBCD"}:
                    decimal = check_decimal(test, family, opcode)
                    decimal_inputs[family, decimal] += 1
                print(family, index, opcode, vector, decimal, file=names)
                write_state(output, initial, False)
                write_state(output, test["final"], opcode == 0x4E72 and not vector)
            if position != len(data):
                raise ValueError(path)
    print("Decimal inputs", decimal_inputs)
    print(len(opcodes), "distinct opcodes", vectors, "outside reference", missing)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
