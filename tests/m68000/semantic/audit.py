"""Compare MC68000 semantics with pinned SingleStepTests v1, one case at a time."""

import argparse
import struct
from collections import Counter
from pathlib import Path

from execute import FORMS, Processor
from machine import BUS, LONG


def cases(path):
    from decode import decode_test

    data = path.read_bytes()
    if struct.unpack_from("<II", data) != (0x1A3F5D71, 2500):
        raise ValueError(path)
    position = 8
    for index in range(2500):
        position, test = decode_test(data, position)
        yield index, test
    if position != len(data):
        raise ValueError(path)


def observed_vector(events):
    """A supervisor data read pair at the fixed vector table, after stacking."""
    reads = [
        event[3]
        for event in events
        if event[0] == "r" and event[2] == 5 and event[3] < 192
    ]
    for address, following in zip(reads, reads[1:]):
        if address % 4 == 0 and following == address + 2:
            return address // 4
    return 0


def committed_bytes(events):
    writes = {}
    for event in events:
        if event[0] != "w":
            continue
        address = event[3]
        value = event[5]
        if event[6]:
            writes[address] = value >> 8
        if event[7]:
            writes[address | 1] = value & 255
    return writes


def read_memory(memory, base, width):
    value = 0
    for offset in range(width):
        value = (value << 8) | memory[(base + offset) & BUS]
    return value


def compare_fault(cpu, test, memory, differences, observations):
    """Check invariant frame fields separately from partial execution."""
    stack = test["final"]["ssp"]
    saved_pc = read_memory(memory, stack + 10, 4)
    instruction = read_memory(memory, stack + 6, 2)
    saved_sr = read_memory(memory, stack + 8, 2)
    address = read_memory(memory, stack + 2, 4)
    access = read_memory(memory, stack, 2)
    displacement = (saved_pc - cpu.start) & LONG
    observations["saved PC displacement"] = displacement
    if (access & 0xFFE0) == (instruction & 0xFFE0):
        observations["access high bits match stacked IR"] = access >> 5
    if saved_pc != cpu.cursor:
        observations["saved PC differs from cursor"] = (cpu.cursor, saved_pc)
    if cpu.fault.function & 3 == 1 and displacement not in {2, 4, 6, 8, 10}:
        differences["data fault saved PC range"] = displacement
    if instruction != cpu.opcode:
        differences["stacked instruction"] = (cpu.opcode, instruction)
        if instruction == read_memory(dict(test["initial"]["ram"]), cpu.cursor, 2):
            observations["IR is next word"] = instruction
    if saved_sr != cpu.saved_sr:
        observations["partially updated stacked SR"] = (cpu.saved_sr, saved_sr)
    if (saved_sr | 0x2000) & ~0x8000 != test["final"]["sr"]:
        differences["stacked/live SR"] = (saved_sr, test["final"]["sr"])
    expected_access = cpu.fault.function | (0 if cpu.fault.writing else 16)
    if access & 31 != expected_access:
        differences["function or direction"] = (expected_access, access & 31)
    form = FORMS[cpu.opcode]
    if address != cpu.fault.address:
        # A longword predecrement can start with the low word on a 16-bit bus.
        if (
            form.size == "l"
            and "pai" in (form.first[:3], form.second[:3])
            and address == (cpu.fault.address + 2) & LONG
        ):
            observations["low word first"] = address
        else:
            differences["fault address"] = (cpu.fault.address, address)
    if "transactions" not in test:
        return  # Single-step core probes expose final state only.
    failed = [event for event in test["transactions"] if event[0] in {"re", "we"}]
    expected_cycle = (
        "we" if cpu.fault.writing else "re",
        cpu.fault.function,
        address & 0xFFFFFE,
    )
    cycles = [(event[0], event[2], event[3]) for event in failed]
    if cycles != [expected_cycle]:
        differences["failed cycle"] = (expected_cycle, cycles)


def compare(cpu, test, *, reported_vector=None):
    final = test["final"]
    vector = reported_vector
    if vector is None:
        vector = observed_vector(test["transactions"])
    differences = {}
    observations = {}
    if cpu.vector != vector:
        differences["vector"] = (cpu.vector, vector)
    for register, value in cpu.registers.items():
        if value == final[register]:
            continue
        change = (value, final[register])
        if cpu.fault and cpu.pending.get(register) == final[register]:
            observations["partial " + register] = change
        elif (
            cpu.fault
            and FORMS[cpu.opcode].instruction == "cmpm.l"
            and register == f"a{cpu.opcode & 7}"
            and register in cpu.pending
            and final[register] == (cpu.pending[register] + 2) & LONG
        ):
            observations["CMPM.L source advanced one word"] = change
        elif register == cpu.invalid_target and (value ^ final[register]) < 256:
            observations["nondecimal result"] = change
        else:
            differences[register] = change
    pc = (final["pc"] - (0 if cpu.stopped else 4)) & LONG
    if cpu.pc != pc:
        differences["pc"] = (cpu.pc, pc)
    changed = (cpu.sr ^ final["sr"]) & ~cpu.undefined
    if changed:
        if cpu.invalid_target is not None and not changed & ~0x15:
            observations["nondecimal flags"] = (cpu.sr, final["sr"])
        elif cpu.fault and changed & ~15 == 0 and FORMS[cpu.opcode].row == "MOVE":
            observations["partial MOVE flags"] = (cpu.sr, final["sr"])
        else:
            differences["sr"] = (cpu.sr, final["sr"])
    memory = dict(test["initial"]["ram"])
    memory.update(final["ram"])
    if reported_vector is None:
        writes = committed_bytes(test["transactions"])
        if cpu.writes != writes.keys():
            differences["written addresses"] = sorted(cpu.writes ^ writes.keys())
        if any(memory.get(address) != value for address, value in writes.items()):
            differences["bus vs final RAM"] = True
    if cpu.fault and vector == 3:
        compare_fault(cpu, test, memory, differences, observations)
    for address in sorted(cpu.writes | memory.keys()):
        expected = cpu.memory.get(address, 0)
        observed = memory.get(address, 0)
        changed = expected ^ observed
        if not changed:
            continue
        if cpu.fault and (address - cpu.registers["ssp"]) & BUS < 14:
            continue  # Decoded and compared above, including the entire stacked SR.
        if cpu.frame is not None and address == (cpu.frame + 1) & BUS:
            changed &= ~cpu.undefined
        if changed:
            field = (address, expected, observed)
            if address == cpu.invalid_target:
                observations["nondecimal result"] = field
            else:
                differences.setdefault("ram", field)
    return differences, observations


def classify(cpu):
    if cpu.fault:
        return "address error"
    if cpu.invalid_target is not None:
        return "nondecimal"
    if cpu.special - {"ignored scale"}:
        return "edge"
    return "documented"


def audit(directory, details, show_observations):
    totals = Counter()
    findings = Counter()
    observations = Counter()
    coverage = Counter()
    opcodes = set()
    offsets = Counter()
    paths = sorted(directory.glob("*.json.bin"))
    if len(paths) != 127:
        raise ValueError("Expected 127 files")
    for path in paths:
        family = path.name.removesuffix(".json.bin")
        for index, test in cases(path):
            cpu = Processor(test["initial"])
            try:
                cpu.step()
                differences, notes = compare(cpu, test)
            except Exception as error:
                raise RuntimeError((path, index, test["name"])) from error
            form = FORMS.get(cpu.opcode)
            coverage[form.row if form else "Line A/F"] += 1
            opcodes.add(cpu.opcode)
            group = classify(cpu)
            totals[group] += 1
            observations.update(cpu.special)
            if (
                cpu.fault and cpu.fault.writing
                and form.row == "MOVE" and form.second == "paid"
            ):
                observations["predecrement write fault " + form.size] += 1
            if cpu.undefined:
                observations["undefined flags masked"] += 1
            if cpu.vector:
                observations[f"vector {cpu.vector}"] += 1
            if any(key.startswith("partial a") for key in notes):
                observations["pending address update absent"] += 1
            if any(key.startswith("partial d") for key in notes):
                observations["pending data update absent"] += 1
            if "saved PC displacement" in notes:
                offset = notes["saved PC displacement"]
                offsets[offset if offset in (2, 4, 6, 8, 10) else "other"] += 1
            observations.update(notes.keys())
            if "nondecimal result" in notes or "nondecimal flags" in notes:
                observations["nondecimal projection differs"] += 1
            if differences:
                totals["cases with findings"] += 1
                for field in differences:
                    findings[group, family, field] += 1
                if details:
                    print(family, index, f"{cpu.opcode:04x}", differences)
            if show_observations and (cpu.special or cpu.undefined or notes):
                final = test["final"]
                if cpu.invalid_target is not None:
                    target = cpu.invalid_target
                    if isinstance(target, str):
                        result = final[target] & 255
                    else:
                        result = dict(final["ram"])[target]
                    notes["observed BCD byte and CCR"] = (result, final["sr"] & 31)
                if cpu.fault:
                    notes["observed frame"] = hex(
                        read_memory(dict(final["ram"]), final["ssp"], 14)
                    )
                print(
                    family, index, sorted(cpu.special), notes,
                    "undefined bits", hex(cpu.undefined & final["sr"]),
                )
    print(len(opcodes), "first words across", len(paths), "files")
    print("Missing rows", sorted({form.row for form in FORMS.values()} - coverage.keys()))
    print("Counts", dict(totals))
    print("Observations", dict(sorted(observations.items())))
    print("Saved PC offsets", dict(offsets))
    for key, count in findings.most_common():
        print(key, count)
    return totals["cases with findings"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--details", action="store_true")
    parser.add_argument("--observations", action="store_true")
    parser.add_argument("--strict", action="store_true")
    args = parser.parse_args()
    count = audit(args.directory, args.details, args.observations)
    if args.strict and count:
        raise SystemExit(1)
