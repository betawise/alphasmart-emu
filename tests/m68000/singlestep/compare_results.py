"""Compare all recorded states, keeping undefined CCR differences visible."""

import argparse
import struct
from collections import Counter, defaultdict
from pathlib import Path

RESULT = struct.Struct("<42I")
NO_DIFFERENCE = 1 << 24
CORES = ("moira", "musashi", "qemu", "slot-zero", "unicorn")
REGISTERS = [f"D{i}" for i in range(8)] + [f"A{i}" for i in range(7)]
REGISTERS.extend(["USP", "SSP", "SR", "PC"])


def undefined_flags(family, status, vector):
    """Only relax documented flags on normally completed instructions."""
    if vector:
        return 0
    if family in {"ABCD", "SBCD", "NBCD"}:
        return 0x0A
    if family in {"DIVS", "DIVU"} and status & 2:
        return 0x0C
    if family == "CHK":
        return 0x0F
    return 0


def compare_case(record, family, vector, extended=False):
    expected = record[:19]
    actual = record[19:38]
    reported, address, before, after = record[38:]
    if reported == 0xFFFFFFFF:
        return ["incomplete"], "no result"
    if extended:
        before, after = divmod(after, 256)
    differences = []
    if reported != vector:
        differences.append("vector")
    if expected[:8] != actual[:8]:
        differences.append("D")
    if expected[8:15] != actual[8:15]:
        differences.append("A")
    if expected[15:17] != actual[15:17]:
        differences.append("SP")
    changed = expected[17] ^ actual[17]
    if changed & 31:
        differences.append("CCR")
    if changed & ~31:
        differences.append("upperSR")
    if expected[18] != actual[18]:
        differences.append("PC")
    if address != NO_DIFFERENCE:
        differences.append("RAM")
    if not differences:
        return [], ""
    if differences == ["CCR"] and not changed & ~undefined_flags(family, expected[17], vector):
        differences.append("undefinedOnly")
    detail = [
        f"{name}={wanted:x}/{observed:x}"
        for name, wanted, observed in zip(REGISTERS, expected, actual)
        if wanted != observed
    ]
    if reported != vector:
        detail.append(f"vector={vector}/{reported}")
    if address != NO_DIFFERENCE:
        detail.append(f"RAM[{address:06x}]={before:02x}/{after:02x}")
    return differences, " ".join(detail)


def summarize(directory, core, details):
    extended = (directory / f"{core}.delta").is_file()
    groups = defaultdict(Counter)
    decimal = defaultdict(Counter)
    reported_vectors = defaultdict(Counter)
    families = defaultdict(Counter)
    with (directory / f"{core}.out").open("rb") as results:
        with (directory / "cases.txt").open() as names:
            for line in names:
                family, index, opcode, number, digits = line.split()
                vector = int(number)
                group = "normal" if not vector else "address" if vector == 3 else "other"
                record = RESULT.unpack(results.read(RESULT.size))
                fields, detail = compare_case(record, family, vector, extended)
                counts = groups[group]
                counts["total"] += 1
                if not vector and family in {"DIVS", "DIVU"} and not record[38]:
                    if record[36] & 1:
                        counts["divideCarry"] += 1
                if record[38] != vector:
                    reported_vectors[group][record[38]] += 1
                if not vector and not record[38]:
                    groups["completed"]["total"] += 1
                    if fields:
                        groups["completed"]["different"] += 1
                        groups["completed"].update(fields)
                if digits != "-":
                    decimal[digits]["total"] += 1
                    if fields and "undefinedOnly" not in fields:
                        decimal[digits][family] += 1
                if fields:
                    counts.update(fields)
                    families[group, family].update(fields)
                    if "incomplete" not in fields:
                        counts["different"] += 1
                        families[group, family]["different"] += 1
                    if details:
                        print(core, family, index, f"{int(opcode):04x}", group, detail)
        total = sum(groups[key]["total"] for key in ("normal", "address", "other"))
        if results.read(1) or total != 317500:
            raise ValueError(f"Wrong test count for {core}")
    for group, counts in groups.items():
        print(core, group, dict(counts))
    for group, counts in reported_vectors.items():
        print(core, group, "unexpected vector or event", dict(counts))
    for digits, counts in decimal.items():
        print(core, digits, "BCD beyond undefined flags", dict(counts))
    for (group, family), counts in sorted(families.items()):
        print(core, group, family, dict(counts))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--details", action="store_true", help="print expected/actual values")
    args = parser.parse_args()
    for name in CORES:
        summarize(args.directory, name, args.details)
