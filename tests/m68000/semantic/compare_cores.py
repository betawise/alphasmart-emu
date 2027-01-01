"""Score execution against the manual and compatibility against SST separately."""

import argparse
import struct
from collections import Counter, defaultdict
from contextlib import ExitStack
from pathlib import Path

from audit import cases, compare, read_memory
from execute import FORMS, Processor
from machine import BUS, LONG, REGISTER_NAMES

CORES = ("moira", "musashi", "qemu", "slot-zero", "unicorn")
RESULT = struct.Struct("<42I")
DELTA = struct.Struct("<I")
NAMES = (*REGISTER_NAMES, "sr", "pc")


class Results:
    def __init__(self, stack, directory, name):
        self.name = name
        self.host = name in {"unicorn", "slot-zero"}
        self.output = stack.enter_context((directory / f"{name}.out").open("rb"))
        self.changes = stack.enter_context((directory / f"{name}.delta").open("rb"))
        self.counts = defaultdict(Counter)
        self.families = defaultdict(Counter)
        self.events = defaultdict(Counter)
        self.compatibility_families = defaultdict(Counter)
        self.case = None

    def read(self, cpu, test):
        """Reconstruct the core's complete final RAM from lossless sparse deltas."""
        record = RESULT.unpack(self.output.read(RESULT.size))
        if record[38] == LONG:
            if record != (LONG,) * 42 or self.name != "unicorn":
                raise ValueError("Unexpected incomplete record")
            return None, None
        expected = test["final"]
        correction = 0 if cpu.stopped else 4
        state = tuple(expected[key] for key in NAMES[:-1])
        if record[:19] != (*state, (expected["pc"] - correction) & LONG):
            raise ValueError(f"Case order mismatch in {self.name}")
        actual = dict(zip(NAMES, record[19:38]))
        actual["pc"] = (actual["pc"] + correction) & LONG
        memory = dict(test["initial"]["ram"])
        memory.update(expected["ram"])
        count = record[40]
        self.changed_bytes = count
        data = self.changes.read(DELTA.size * count)
        if len(data) != DELTA.size * count:
            raise ValueError("Truncated delta file")
        lowest = BUS + 1
        for (entry,) in DELTA.iter_unpack(data):
            address = entry >> 8
            value = entry & 255
            if memory.get(address, 0) == value:
                raise ValueError("Redundant RAM delta")
            memory[address] = value
            lowest = min(address, lowest)
        if lowest != record[39]:
            raise ValueError("Misaligned delta stream")
        actual["ram"] = memory
        return record[38], actual

    def sample(self, metric, differs):
        counts = self.counts[metric]
        counts["tested"] += 1
        if differs:
            counts["different"] += 1
            family, index, opcode, details = self.case
            self.compatibility_families[metric][family] += 1
            if details:
                print(self.name, family, index, f"{opcode:04x}", "compatibility", metric)

    def compatibility(self, cpu, test, actual, event, differences):
        """Only compare fields actually observable on the selected path."""
        final = test["final"]
        same_event = event == cpu.vector
        if not cpu.vector and cpu.invalid_target is None:
            # Noncanonical operands have no unique manual result. Compare
            # their visible state with the corpus, still masking undefined bits.
            edge_mismatch = not same_event
            if cpu.special:
                edge_mismatch |= any(
                    actual[key] != final[key] for key in NAMES if key != "sr"
                )
                edge_mismatch |= bool((actual["sr"] ^ final["sr"]) & ~cpu.undefined)
                edge_mismatch |= bool(self.changed_bytes)
            for label in sorted(cpu.special - {"ignored scale"}):
                self.sample(label, edge_mismatch)
            if "ignored scale" in cpu.special and "index bit 8" not in cpu.special:
                self.sample("scale without bit 8", edge_mismatch)
        target = cpu.invalid_target
        if target is not None:
            self.sample("invalid BCD event", not same_event)
            if same_event:
                if isinstance(target, str):
                    byte = (actual[target] ^ final[target]) & 255
                else:
                    byte = actual["ram"][target] ^ dict(final["ram"])[target]
                flags = (actual["sr"] ^ final["sr"]) & 0x15
                self.sample("invalid BCD result or XZC", byte or flags)
                self.sample("invalid BCD byte", byte)
        if cpu.undefined and same_event and not (self.host and event):
            bits = (actual["sr"] ^ final["sr"]) & cpu.undefined
            self.sample("undefined flags", bits)
            if not differences and target is None:
                self.sample("undefined flags on matching defined state", bits)
        if not cpu.fault or not same_event or self.host:
            return
        if FORMS[cpu.opcode].row == "UNLK":
            self.sample("UNLK fault USP", actual["usp"] != final["usp"])
        for register in cpu.pending:
            self.sample(
                "fault " + (register if len(register) > 2 else register[0]) + " writeback",
                actual[register] != final[register],
            )
            if (
                FORMS[cpu.opcode].instruction == "cmpm.l"
                and register == f"a{cpu.opcode & 7}"
                and final[register] == (cpu.pending[register] + 2) & LONG
            ):
                self.sample("CMPM half update", actual[register] != final[register])
        if FORMS[cpu.opcode].row == "MOVE":
            self.sample("MOVE fault CCR", (actual["sr"] ^ final["sr"]) & 31)
        if actual["ssp"] != final["ssp"]:
            return
        stack = final["ssp"]
        memory = dict(final["ram"])
        for label, offset, width, bits in (
            ("fault saved PC", 10, 4, LONG),
            ("access unused bits", 0, 2, 0xFFE0),
            ("fault bus address", 2, 4, LONG),
        ):
            predicted = read_memory(actual["ram"], stack + offset, width)
            observed = read_memory(memory, stack + offset, width)
            self.sample(label, (predicted ^ observed) & bits)
        instruction = read_memory(memory, stack + 6, 2)
        if instruction != cpu.opcode:
            captured = read_memory(actual["ram"], stack + 6, 2)
            self.sample("disputed stacked IR", captured != instruction)

    def score(self, cpu, test, family, index, details):
        self.case = family, index, cpu.opcode, details
        event, actual = self.read(cpu, test)
        group = category(cpu)
        counts = self.counts[group]
        counts["total"] += 1
        canonical = not (cpu.special - {"ignored scale"})
        if cpu.vector and canonical:
            subset = self.counts[group + " canonical"]
            subset["total"] += 1
            if actual is None:
                subset["incomplete"] += 1
        if actual is None:
            counts["incomplete"] += 1
            return
        if event != cpu.vector:
            self.events[group][cpu.vector, event] += 1
            differences = {"event": (cpu.vector, event)}
        elif event and self.host:
            counts["event only"] += 1
            return
        else:
            # A different frame length precludes interpreting offsets as a
            # 68000 frame. Report the stack mismatch, not fabricated fields.
            if cpu.fault and actual["ssp"] != cpu.registers["ssp"]:
                differences = {"frame SP": (cpu.registers["ssp"], actual["ssp"])}
            else:
                case = {"initial": test["initial"], "final": actual}
                differences, _ = compare(cpu, case, reported_vector=event)
        if cpu.fault and FORMS[cpu.opcode].row == "UNLK":
            # Fault-time USP writeback can precede or follow the failed read.
            source = cpu.register(8 + (cpu.opcode & 7))
            frame_base = test["initial"][source]
            if actual["usp"] in {frame_base, (frame_base + 4) & LONG}:
                differences.pop("usp", None)
        self.compatibility(cpu, test, actual, event, differences)
        if cpu.vector and canonical and differences:
            subset["different"] += 1
            if "event" in differences:
                subset["event"] += 1
        if not differences:
            return
        counts["different"] += 1
        self.families[group][family] += 1
        fields = set()
        for field in differences:
            if field in REGISTER_NAMES[:15]:
                field = field[0].upper()
            if field == "sr":
                changed = (cpu.sr ^ actual["sr"]) & ~cpu.undefined
                if changed & 31:
                    fields.add("CCR")
                if changed & ~31:
                    fields.add("upper SR")
            else:
                fields.add(field)
        counts.update(fields)
        if details:
            print(self.name, family, index, f"{cpu.opcode:04x}", group, differences)

    def finish(self):
        if self.output.read(1) or self.changes.read(1):
            raise ValueError(f"Trailing output for {self.name}")
        for label, counts in sorted(self.counts.items()):
            print(self.name, label, dict(counts))
        for label, counts in sorted(self.events.items()):
            print(self.name, label, "events", counts.most_common())
        for label, counts in sorted(self.families.items()):
            print(self.name, label, "by family", counts.most_common())
        for label, counts in sorted(self.compatibility_families.items()):
            print(self.name, "compatibility", label, "by family", counts.most_common())


def category(cpu):
    if cpu.fault:
        return "address error"
    if cpu.vector:
        return "other exception"
    if cpu.invalid_target is not None:
        return "nondecimal"
    if cpu.special - {"ignored scale"}:
        return "edge"
    return "normal"


def run(directory, details):
    paths = sorted((directory / "sst/v1").glob("*.json.bin"))
    if len(paths) != 127:
        raise ValueError("Expected 127 corpus files")
    with ExitStack() as stack:
        readers = [Results(stack, directory, name) for name in CORES]
        for path in paths:
            family = path.name.removesuffix(".json.bin")
            for index, test in cases(path):
                cpu = Processor(test["initial"])
                cpu.step()
                for reader in readers:
                    reader.score(cpu, test, family, index, details)
        for reader in readers:
            reader.finish()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--details", action="store_true")
    args = parser.parse_args()
    run(args.directory, args.details)
