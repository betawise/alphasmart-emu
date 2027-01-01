"""Compare every decimal result and all five flags, including undefined N/V."""

import struct
import sys
from pathlib import Path

from check_dispatch import combine

SIGNATURES = (
    0x0F005712, 0xB009E1FE, 0x41C7DE4B, 0xFC124E6C,
    0x306783E9, 0x69901326, 0xFA274C97, 0xC80D8397,
)
HARDWARE = 0x7080CA41
HEADER = struct.Struct(">9I")
BINARY = ("register", "predecrement", "shared A7")
UNARY = (
    "register", "indirect", "postincrement", "predecrement",
    "displacement", "indexed", "absolute short", "absolute long",
)


def check_header(path, data):
    *signatures, result = HEADER.unpack_from(data)
    if tuple(signatures) != SIGNATURES or combine(signatures) != result:
        raise ValueError(f"{path}: inconsistent dispatcher output {signatures!r}")
    if result != HARDWARE:
        raise ValueError(f"{path}: AS3000 checksum mismatch {result:08X}")
    print(f"{path}: DebugTool {result:08X}")


def compare_samples(label, actual, reference, inputs):
    if actual == reference:
        return
    first = next(i for i, pair in enumerate(zip(actual, reference)) if pair[0] != pair[1])
    flags, operands = divmod(first // 2, inputs)
    start = first - first % 2
    raise ValueError(
        f"{label} initial CCR={flags:02X} operands={operands:04X} "
        f"observed CCR/result={actual[start:start + 2].hex()} "
        f"expected={reference[start:start + 2].hex()}"
    )


def main(qemu_path, moira_path):
    qemu = qemu_path.read_bytes()
    moira = moira_path.read_bytes()
    groups = (("ABCD", BINARY, 65536), ("SBCD", BINARY, 65536), ("NBCD", UNARY, 256))
    count = sum(32 * inputs * len(modes) for _, modes, inputs in groups)
    for path, data in ((qemu_path, qemu), (moira_path, moira)):
        if len(data) != HEADER.size + 2 * count:
            raise ValueError(f"{path}: unexpected output size {len(data)}")
        check_header(path, data)

    offset = HEADER.size
    for operation, modes, inputs in groups:
        size = 2 * 32 * inputs
        register = moira[offset:offset + size]
        for mode in modes:
            end = offset + size
            label = f"{operation} {mode}"
            compare_samples(label, qemu[offset:end], moira[offset:end], inputs)
            compare_samples(label, moira[offset:end], register, inputs)
            offset = end
        print(f"{operation}: {inputs} inputs x 32 flag states x {len(modes)} forms")
    print(f"PASS {count:,} result bytes and full CCRs")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
