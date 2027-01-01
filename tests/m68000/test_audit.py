"""Boundary cases for the MC68000 first-word audit."""

import unittest
from pathlib import Path
from unittest.mock import mock_open, patch

from compare import expand_opcode_mask, expected_dispatch, read_mame_decoder
from cores import Observation, discrepancy, instruction_bytes, read_observations
from manual import build_reference


class AuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.forms = build_reference()

    def test_masks_wrap_at_sixteen_bits(self):
        self.assertEqual(list(expand_opcode_mask(0x4E71, 0xFFFF)), [0x4E71])
        self.assertEqual(list(expand_opcode_mask(0x4800, 0xFFF6)), [0x4800, 0x4801, 0x4808, 0x4809])

    def test_later_cpu_and_reserved_words(self):
        for word in (
            0x4808,
            0x4848,
            0x4E74,
            0x4E7A,
            0x4E7B,
            0x0E10,
            0x42C0,
            0x49C0,
            0x4C00,
            0x0C3A,
            0x4A7A,
            0x4A48,
            0x1008,
            0x5008,
        ):
            self.assertNotIn(word, self.forms, hex(word))
        self.assertEqual(self.forms[0x4AFC].instruction, "illegal")
        self.assertEqual(self.forms[0x5048].second, "as")

    def test_bit_and_branch_boundaries(self):
        self.assertEqual(self.forms[0x013C].second, "imm")
        self.assertNotIn(0x083C, self.forms)
        self.assertEqual(self.forms[0x0100].size, "l")
        self.assertEqual(self.forms[0x0110].size, "b")
        for branch in range(0x6000, 0x7000, 256):
            self.assertEqual(self.forms[branch].first, "rel16")
            self.assertEqual(self.forms[branch | 255].first, "rel8")

    def test_direction_and_implicit_sizes(self):
        self.assertEqual(self.forms[0x48A0].first, "listp")
        self.assertNotIn(0x4898, self.forms)
        self.assertEqual(self.forms[0x4C98].first, "aips")
        self.assertNotIn(0x4CA0, self.forms)
        self.assertEqual(self.forms[0x44D0].size, "w")
        self.assertEqual(self.forms[0xE0D0].size, "w")
        self.assertEqual(self.forms[0xE080].size, "l")
        self.assertEqual(self.forms[0x4840].instruction, "swap")
        self.assertEqual(self.forms[0x4850].instruction, "pea")

    def test_operand_extension_lengths(self):
        for word, length in [
            (0x4E71, 2),  # NOP
            (0x60FF, 2),  # BRA -1
            (0x6000, 4),  # BRA.W
            (0x013C, 4),  # dynamic BTST, immediate destination
            (0x0839, 8),  # static BTST, absolute long
            (0x48E7, 4),  # MOVEM.L register list
            (0x23FC, 10),  # MOVE.L immediate to absolute long
        ]:
            self.assertEqual(instruction_bytes(self.forms[word]), length, hex(word))

    def test_decode_versus_execution_exception(self):
        branch = self.forms[0x60FF]
        self.assertIsNone(discrepancy(0x60FF, branch, Observation(3, "step", 0)))
        self.assertEqual(
            discrepancy(0x60FF, branch, Observation(0, "branch", 6)),
            "wrong instruction length",
        )
        self.assertEqual(discrepancy(0x60FF, branch, Observation(4, "undef", 2)), "rejected legal")
        self.assertEqual(
            discrepancy(0x4848, None, Observation(3, "pea", 2)), "address instead of illegal"
        )
        self.assertEqual(
            discrepancy(0xF620, None, Observation(0, "step", 0)), "wrong line exception"
        )
        self.assertEqual(
            discrepancy(0x4E71, self.forms[0x4E71], Observation(0, "reset", 2)),
            "wrong decoder family",
        )

    def test_incomplete_or_duplicate_streams_fail(self):
        for data in ("", "0000 4 undef 2\n", "0000 0 step 0\n0000 0 step 0\n"):
            with patch.object(Path, "open", mock_open(read_data=data)):
                with self.assertRaises(ValueError):
                    list(read_observations(Path("test.out")))

    def test_workspace_mame_dispatch(self):
        directory = Path(__file__).resolve().parents[3] / "mame/src/devices/cpu/m68000"
        if not directory.is_dir():
            self.skipTest("Local MAME sources unavailable")
        decoder = read_mame_decoder(directory)
        for word in range(65536):
            dispatch, _ = expected_dispatch(word, self.forms.get(word))
            self.assertEqual(decoder.get(word, ("illegal", "-", "-")), dispatch, hex(word))
