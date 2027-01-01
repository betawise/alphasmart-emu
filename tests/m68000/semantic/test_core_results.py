"""Exercise sparse core results and the boundary between the two scorecards."""

import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path

from compare_cores import DELTA, NAMES, RESULT, Results
from machine import BUS
from test_semantics import machine


class CoreResultsTests(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.stack = stack
        self.directory = Path(stack.enter_context(tempfile.TemporaryDirectory()))

    def fixture(self, opcode, **registers):
        self.cpu = machine(opcode, **registers)
        self.test = {"initial": {"ram": list(self.cpu.memory.items())}}
        self.cpu.step()
        self.final = dict(self.cpu.registers, pc=self.cpu.pc + 4, sr=self.cpu.sr)
        self.final["ram"] = list(self.cpu.memory.items())
        self.test["final"] = self.final

    def score(self, name="moira", delta=None, **overrides):
        delta = delta or {}
        expected = dict(self.final, pc=self.cpu.pc)
        actual = dict(expected, **overrides)
        values = [state[key] for state in (expected, actual) for key in NAMES]
        detail = [self.cpu.vector, min(delta, default=BUS + 1), len(delta), 0]
        (self.directory / f"{name}.out").write_bytes(RESULT.pack(*values, *detail))
        changes = b"".join(DELTA.pack(address << 8 | byte) for address, byte in delta.items())
        (self.directory / f"{name}.delta").write_bytes(changes)
        reader = Results(self.stack, self.directory, name)
        reader.score(self.cpu, self.test, "fixture", 0, False)
        return reader.counts

    def test_undefined_and_defined_bits(self):
        self.fixture(0xC101, d0=0x11, d1=0x22)
        scores = self.score(sr=self.cpu.sr ^ 10)
        self.assertEqual(scores["normal"]["different"], 0)
        self.assertEqual(scores["undefined flags"]["different"], 1)
        scores = self.score(sr=self.cpu.sr ^ 11)
        self.assertEqual(scores["normal"]["CCR"], 1)

    def test_undefined_stacked_flags_do_not_hide_second_byte(self):
        self.fixture(0x4181, d0=10, d1=3)
        low = self.cpu.frame + 1
        scores = self.score(delta={low: self.cpu.memory[low] ^ 7, 0xFFFFFF: 255})
        self.assertEqual(scores["other exception"]["ram"], 1)
        scores = self.score(delta={low: self.cpu.memory[low] ^ 7})
        self.assertEqual(scores["other exception"]["different"], 0)

    def test_host_exception_has_no_synthetic_frame(self):
        self.fixture(0x4E40)
        scores = self.score(name="unicorn", ssp=0x8000)
        self.assertEqual(scores["other exception"]["event only"], 1)
        self.assertEqual(scores["other exception"]["different"], 0)

    def test_invalid_digit_does_not_hide_upper_bits(self):
        self.fixture(0xC101, d0=0xFA, d1=1)
        scores = self.score(d0=self.final["d0"] ^ 0x101)
        self.assertEqual(scores["nondecimal"]["D"], 1)
        self.assertEqual(scores["invalid BCD byte"]["different"], 1)
