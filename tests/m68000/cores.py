"""Compare one ordered stream per CPU with the MC68000 first-word reference."""

import argparse
from collections import defaultdict
from pathlib import Path
from typing import NamedTuple

from manual import build_reference

WORD_COUNT = 1 << 16
RESERVED_SIZE = -1
ADDRESS_ERROR = 3
ILLEGAL = 4
PRIVILEGE = 8
HALT = 0x10001
DEBUG = 0x10002
LINE_A = 10
LINE_F = 11
EXTENSION_WORD = {
    "das",
    "dad",
    "dais",
    "daid",
    "dpc",
    "dpci",
    "adr16",
    "rel16",
    "imm8",
    "imm16",
    "i16u",
    "list",
    "listp",
    "imm",
}


class Observation(NamedTuple):
    vector: int
    handler: str
    length: int


def read_observations(path):
    with path.open() as stream:
        for word in range(WORD_COUNT):
            fields = stream.readline().split()
            if len(fields) != 4 or fields[0] != f"{word:04x}":
                raise ValueError(f"{path}: missing or unordered observation at {word:04x}")
            _, vector, handler, length = fields
            yield Observation(int(vector), handler, int(length))
        if stream.read():
            raise ValueError(f"{path}: trailing observations")


def expected_vector(word, form):
    if word >> 12 == 10:
        return LINE_A
    if word >> 12 == 15:
        return LINE_F
    if form is None or form.instruction == "illegal":
        return ILLEGAL
    return None


def instruction_bytes(form):
    length = 2
    for operand in (form.first, form.second):
        if operand in EXTENSION_WORD:
            length += 2
        elif operand in ("imm32", "adr32"):
            length += 4
    return length


def expected_handler(word, form):
    """Map Motorola instruction forms to shared TCG decoder families."""
    row = form.row
    if row.endswith(" static"):
        return "bitop_im"
    if row.endswith(" dynamic"):
        return "bitop_reg"
    if row.endswith((" memory", " register")):
        family = "rotate" if row.startswith("RO") else "shift"
        if row.endswith(" memory"):
            return family + "_mem"
        width = {"b": "8", "w": "16", "l": ""}[form.size]
        source = "_im" if form.first == "imm3" else "_reg"
        return family + width + source
    if row in ("ABCD", "SBCD", "ADDX", "SUBX"):
        return row.lower() + ("_mem" if form.first == "pais" else "_reg")
    if row == "EXG":
        return "exg_" + form.first[0] + form.second[0]
    if row == "MOVE USP":
        return "move_from_usp" if form.first == "usp" else "move_to_usp"
    if row.startswith("MOVE "):
        return row.lower().replace(" ", "_")
    if word < 0x1000 and row != "MOVEP":
        return "arith_im"
    return {
        "MOVEA": "move",
        "BRA": "branch",
        "BSR": "branch",
        "Bcc": "branch",
        "ADD": "addsub",
        "SUB": "addsub",
        "ADDQ": "addsubq",
        "SUBQ": "addsubq",
        "JMP": "jump",
        "JSR": "jump",
        "DIVU": "divw",
        "DIVS": "divw",
        "MULU": "mulw",
        "MULS": "mulw",
    }.get(row, row.lower())


def discrepancy(word, form, result):
    expected = expected_vector(word, form)
    if expected is not None:
        if result.vector == expected:
            return None
        if expected != ILLEGAL:
            return "wrong line exception"
        if result.vector == RESERVED_SIZE:
            return "unreachable size case"
        if result.vector == HALT:
            return "halt instead of illegal"
        if result.vector == DEBUG:
            return "debug instead of illegal"
        if result.vector == ADDRESS_ERROR:
            return "address instead of illegal"
        if result.vector:
            return f"exception {result.vector} instead of illegal"
        return "accepted reserved"
    if result.vector in (ILLEGAL, LINE_A, LINE_F, PRIVILEGE):
        return "rejected legal"
    # A translator emits address errors for invalid modes. A stepping CPU
    # may instead fault on an odd target after a perfectly legal branch.
    if result.handler != "step":
        if result.vector in (ADDRESS_ERROR, RESERVED_SIZE):
            return f"legal emitted exception {result.vector}"
        if result.handler != expected_handler(word, form):
            return "wrong decoder family"
        if result.length != instruction_bytes(form):
            return "wrong instruction length"
    return None


def compare_core(path, reference, verbose=False):
    differences = defaultdict(list)
    for word, result in enumerate(read_observations(path)):
        form = reference.get(word)
        reason = discrepancy(word, form, result)
        if reason:
            label = form.row if form else result.handler
            differences[reason, label].append(word)
            if verbose:
                print(path.stem, f"{word:04x}", reason, label, result)
    print(path.stem, "differences", sum(map(len, differences.values())))
    by_reason = defaultdict(int)
    for (reason, label), words in sorted(differences.items()):
        by_reason[reason] += len(words)
        print(f"  {reason:30} {label:18} {len(words):5}  first ${words[0]:04X}")
    for reason, count in sorted(by_reason.items()):
        print(f"  {reason}: {count}")
    return {word for words in differences.values() for word in words}


def report_shared_differences(mismatches):
    if "qemu" not in mismatches:
        return
    qemu = mismatches["qemu"]
    for name in ("unicorn", "unicorn-slot-zero"):
        if name not in mismatches:
            continue
        other = mismatches[name]
        print(f"QEMU and {name} disagree with the reference on {len(qemu & other)} common words")
        for label, unique in (("qemu", qemu - other), (name, other - qemu)):
            examples = " ".join(f"${word:04X}" for word in sorted(unique)[:8])
            print(f"  {label} only ({len(unique)}), first words {examples}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("streams", type=Path, nargs="+")
    parser.add_argument("--verbose", action="store_true", help="Print every mismatch")
    parser.add_argument("--strict", action="store_true", help="Fail on any difference")
    args = parser.parse_args()
    reference = build_reference()
    mismatches = {}
    for path in args.streams:
        mismatches[path.stem] = compare_core(path, reference, args.verbose)
    report_shared_differences(mismatches)
    raise SystemExit(args.strict and any(mismatches.values()))
