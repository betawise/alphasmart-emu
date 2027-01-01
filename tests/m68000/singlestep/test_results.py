"""Regression tests for distinguishing undefined flags from bad results."""

import unittest

from compare_results import NO_DIFFERENCE, compare_case


class ResultComparisonTests(unittest.TestCase):
    def fields(self, family, expected_sr, actual_sr, vector=0, address=NO_DIFFERENCE):
        expected = [0] * 19
        actual = [0] * 19
        expected[17] = expected_sr
        actual[17] = actual_sr
        record = expected + actual + [vector, address, 1, 2]
        fields, detail = compare_case(record, family, vector)
        return fields

    def test_divide_overflow(self):
        self.assertIn("undefinedOnly", self.fields("DIVS", 2, 14))
        self.assertEqual(self.fields("DIVU", 2, 3), ["CCR"])
        self.assertEqual(self.fields("DIVU", 0, 8), ["CCR"])

    def test_memory_difference_survives_flag_filter(self):
        self.assertIn("undefinedOnly", self.fields("ABCD", 0, 10))
        self.assertEqual(self.fields("ABCD", 0, 10, address=0), ["CCR", "RAM"])

    def test_chk_exception_preserves_comparison(self):
        self.assertIn("undefinedOnly", self.fields("CHK", 0, 8))
        self.assertEqual(self.fields("CHK", 0, 8, vector=6), ["CCR"])

    def test_missing_result_is_not_a_mismatch(self):
        fields, detail = compare_case([0xFFFFFFFF] * 42, "ILLEGAL_LINEF", 11)
        self.assertEqual(fields, ["incomplete"])

    def test_combined_report_keeps_first_byte_pair(self):
        record = [0] * 38 + [0, 0x1234, 19, 0x42FF]
        fields, detail = compare_case(record, "MOVE.w", 0, extended=True)
        self.assertEqual(fields, ["RAM"])
        self.assertEqual(detail, "RAM[001234]=42/ff")
