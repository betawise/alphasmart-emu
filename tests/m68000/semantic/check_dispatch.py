"""Recompute documented byte arithmetic and fault-batch signatures off device."""

import sys
from pathlib import Path

from alu import Arithmetic, ZERO, EXTEND

MASK = 0xFFFFFFFF


def combine(words):
    signature = 0
    for word in words:
        rotated = (signature << 5) | (signature >> 27)
        signature = (rotated + word) & MASK
    return signature


def arithmetic_signature(operation, initial_flags):
    cpu = Arithmetic()
    signature = 0
    for destination in range(256):
        for source in range(256):
            cpu.sr = initial_flags
            result = cpu.arithmetic(operation, destination, source, 1)
            sample = (cpu.sr << 8) | result
            signature = (signature + sample) & MASK
            signature = (signature + (signature << 10)) & MASK
            signature ^= signature >> 6
    return signature


def check_decimal_patch(original, extended):
    patched = bytearray(original.read_bytes())
    if len(patched) != 128:
        raise ValueError("Expected a 128-byte dispatcher")
    patched[0x0D] = 0x04
    patched[0x5B] = 0x09
    patched[0x76:0x80] = bytes.fromhex("001F 8300 001F 4801 001F")
    if patched != extended.read_bytes():
        raise ValueError("DebugTool patch differs from the assembled decimal sweep")


def main():
    if len(sys.argv) == 3:
        check_decimal_patch(Path(sys.argv[1]), Path(sys.argv[2]))
    elif len(sys.argv) != 1:
        raise SystemExit("Usage: check_dispatch.py [original.bin extended.bin]")
    cases = Path(__file__).with_name("fault-cases.txt").read_text().splitlines()
    for column, expected in [(2, 0xE32D0C76), (3, 0x52A8A531)]:
        signature = combine(int(row.split()[column], 16) for row in cases)
        if signature != expected:
            raise ValueError(f"Unexpected fault signature {signature:08X}")

    arithmetic = [
        arithmetic_signature(operation, flags)
        for operation in ("addx", "subx")
        for flags in (ZERO, ZERO | EXTEND)
    ]
    if arithmetic != [0x0F005712, 0xB009E1FE, 0x41C7DE4B, 0xFC124E6C]:
        raise ValueError(f"Unexpected arithmetic signatures {arithmetic}")

    # Nondecimal inputs have no manual prediction. Use emulator observations.
    decimal = [0x306783E9, 0x69901326, 0xFA274C97, 0xC80D8397]
    if combine(arithmetic + decimal) != 0x7080CA41:
        raise ValueError("Unexpected combined signature")
    full_decimal = [0x574865B1, 0x10DCD507, 0x0B1EB752, 0x1A81300F, 0xF9D61265, 0x308029D1]
    if combine(arithmetic + full_decimal) != 0xA0D31C87:
        raise ValueError("Unexpected full decimal signature")
    print("PASS fault signatures and 262144 ADDX/SUBX inputs")


if __name__ == "__main__":
    main()
