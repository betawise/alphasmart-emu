"""Hand-authored MC68000 cases, including instructions missing from SST."""

import unittest
from collections import defaultdict

from alu import CARRY, EXTEND, NEGATIVE, OVERFLOW, ZERO
from audit import compare
from execute import FORMS, Processor
from machine import REGISTER_NAMES


def machine(opcode, *extensions, **overrides):
    initial = dict.fromkeys(REGISTER_NAMES, 0)
    initial.update(pc=0x1004, sr=0x2000, usp=0x4000, ssp=0x8000, ram=[])
    initial.update(overrides)
    cpu = Processor(initial)
    # Only synthetic fixtures provide zero-filled storage for unspecified RAM.
    cpu.memory = defaultdict(int)
    for index, word in enumerate((opcode, *extensions)):
        cpu.write(0x1000 + index * 2, 2, word)
    cpu.writes.clear()
    return cpu


class SemanticsTests(unittest.TestCase):
    def test_all_first_words_dispatch(self):
        for opcode in range(65536):
            cpu = machine(opcode)
            cpu.step()
            if opcode not in FORMS:
                self.assertEqual(cpu.vector, {10: 10, 15: 11}.get(opcode >> 12, 4))
            self.assertEqual(cpu.sr & ~0xA71F, 0)

    def test_illegal_frame_and_bank_switch(self):
        cpu = machine(0x4AFC, sr=0x8011)
        cpu.write(16, 4, 0x2468)
        cpu.step()
        self.assertEqual((cpu.vector, cpu.pc, cpu.sr), (4, 0x2468, 0x2011))
        self.assertEqual(cpu.registers["usp"], 0x4000)
        self.assertEqual(cpu.registers["ssp"], 0x7FFA)
        self.assertEqual(cpu.read(0x7FFA, 2), 0x8011)
        self.assertEqual(cpu.read(0x7FFC, 4), 0x1000)

    def test_divide_by_zero(self):
        for opcode in (0x80FC, 0x81FC):
            cpu = machine(opcode, 0, d0=0x12345678, sr=0x201F)
            cpu.step()
            self.assertEqual(cpu.vector, 5)
            self.assertEqual(cpu.read(0x7FFC, 4), 0x1004)
            self.assertEqual(cpu.undefined, NEGATIVE | ZERO | OVERFLOW)
            self.assertEqual(cpu.sr & (CARRY | EXTEND), EXTEND)
            self.assertEqual(cpu.registers["d0"], 0x12345678)

    def test_signed_division_and_overflow(self):
        cpu = machine(0x81FC, 3, d0=0xFFFFFFF9)
        cpu.step()
        self.assertEqual(cpu.registers["d0"], 0xFFFFFFFE)
        cpu = machine(0x81FC, 0xFFFF, d0=0x80000000, sr=0x2011)
        cpu.step()
        self.assertEqual(cpu.registers["d0"], 0x80000000)
        self.assertEqual(cpu.sr, 0x2012)
        self.assertEqual(cpu.undefined, NEGATIVE | ZERO)

    def test_stack_predecrements(self):
        cpu = machine(0x9F0F, sr=0x2014)
        cpu.write(0x7FFE, 1, 3)
        cpu.write(0x7FFC, 1, 8)
        cpu.step()
        self.assertEqual(cpu.registers["ssp"], 0x7FFC)
        self.assertEqual(cpu.read(0x7FFC, 1), 4)
        self.assertEqual(cpu.sr, 0x2000)

    def test_movem_original_base(self):
        cpu = machine(0x48E0, 0x8080, a0=0x9000, d0=0x12345678)
        cpu.step()
        self.assertEqual(cpu.read(0x8FFC, 4), 0x9000)
        self.assertEqual(cpu.read(0x8FF8, 4), 0x12345678)
        self.assertEqual(cpu.registers["a0"], 0x8FF8)

    def test_zero_count_rotate_through_extend(self):
        cpu = machine(0xE330, d0=0x80, d1=64, sr=0x2012)
        cpu.step()
        self.assertEqual(cpu.registers["d0"], 0x80)
        self.assertEqual(cpu.sr, 0x2019)

    def test_mask_only_undefined_flags(self):
        cpu = machine(0xC101, d0=0x99, d1=1, sr=0x2004)
        cpu.step()
        final = dict(cpu.registers, ram=[], sr=0x201F, pc=0x1006)
        case = {"initial": {"ram": []}, "final": final, "transactions": []}
        cpu.memory.clear()
        self.assertFalse(compare(cpu, case)[0])
        final["sr"] ^= CARRY
        self.assertIn("sr", compare(cpu, case)[0])

    def test_privilege_precedes_operand_fault(self):
        cpu = machine(0x46D0, sr=0, a0=1)
        cpu.step()
        self.assertEqual(cpu.vector, 8)
        self.assertEqual(cpu.read(0x7FFC, 4), 0x1000)

    def test_ignored_scale_and_byte_branch(self):
        cpu = machine(0x43F0, 0x06FE, d0=5, a0=100)
        cpu.step()
        self.assertEqual(cpu.registers["a1"], 103)
        cpu = machine(0x60FF)
        cpu.step()
        self.assertEqual(cpu.vector, 3)
        self.assertEqual(cpu.fault.address, 0x1001)

    def test_word_predecrement_fault(self):
        cpu = machine(0x3300, 0x4E71, a1=0x301, d0=0x1234)
        initial = {"ram": list(cpu.memory.items())}
        cpu.step()
        self.assertEqual(cpu.vector, 3)
        stack = 0x8000 - 14
        self.assertEqual(cpu.read(stack + 2, 4), 0x2FF)
        self.assertEqual(cpu.read(stack + 6, 2), 0x3300)
        self.assertEqual(cpu.read(stack + 10, 4), 0x1002)
        # Simulate a stacked prefetch word without changing the instruction.
        cpu_memory = cpu.memory.copy()
        cpu_memory[stack + 6] = 0x4E
        cpu_memory[stack + 7] = 0x71
        final = dict(cpu.registers, ram=list(cpu_memory.items()), sr=0x2000, pc=4)
        transactions = [["we", 4, 5, 0x2FE]]
        for address in range(stack, 0x8000, 2):
            word = (cpu_memory[address] << 8) | cpu_memory[address + 1]
            transactions.append(["w", 4, 5, address, ".w", word, 1, 1])
        transactions.extend([["r", 4, 5, 12], ["r", 4, 5, 14]])
        case = {"initial": initial, "final": final, "transactions": transactions}
        differences, notes = compare(cpu, case)
        self.assertEqual(differences, {"stacked instruction": (0x3300, 0x4E71)})
        self.assertEqual(notes["IR is next word"], 0x4E71)

    def test_equal_value_write_still_matters(self):
        cpu = machine(0x4210, a0=0x100)
        initial = {"ram": list(cpu.memory.items())}
        cpu.step()
        final = dict(cpu.registers, ram=list(cpu.memory.items()), sr=0x2004, pc=0x1006)
        case = {"initial": initial, "final": final, "transactions": []}
        self.assertEqual(compare(cpu, case)[0], {"written addresses": [0x100]})

    def test_invalid_decimal_does_not_hide_other_registers(self):
        cpu = machine(0xC101, d0=0xF9, d1=1)
        initial = {"ram": list(cpu.memory.items())}
        cpu.step()
        final = dict(cpu.registers, ram=[], sr=cpu.sr, pc=0x1006)
        final["d0"] ^= 0x80
        final["d1"] ^= 1
        case = {"initial": initial, "final": final, "transactions": []}
        differences, notes = compare(cpu, case)
        self.assertEqual(differences, {"d1": (1, 0)})
        self.assertIn("nondecimal result", notes)

    def test_movep_wraps_external_bus_only(self):
        cpu = machine(0x01C8, 0xFFFD, a0=0x12000000, d0=0x11223344)
        cpu.step()
        addresses = [0xFFFFFD, 0xFFFFFF, 1, 3]
        self.assertEqual([cpu.memory[key] for key in addresses], [17, 34, 51, 68])
        self.assertEqual(cpu.registers["a0"], 0x12000000)

    def test_chk_exception_keeps_defined_negative(self):
        cpu = machine(0x41BC, 100, d0=0xFFFF, sr=0x2010)
        cpu.step()
        self.assertEqual(cpu.vector, 6)
        self.assertEqual(cpu.undefined, 7)
        self.assertEqual(cpu.read(0x7FFA, 2), 0x2018)

    def test_extend_arithmetic_sticky_zero(self):
        for status in (0, ZERO):
            cpu = machine(0xD101, d0=0x7A00FFFF, d1=1, sr=status)
            cpu.step()
            self.assertEqual(cpu.registers["d0"], 0x7A00FF00)
            self.assertEqual(cpu.sr, status | EXTEND | CARRY)
