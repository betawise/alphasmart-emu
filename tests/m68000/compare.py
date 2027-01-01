"""Cross-check GoldenCrystal v2.3 and the microcoded MAME decoder against manual.py."""

import argparse
import re
import subprocess
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from hashlib import sha256
from pathlib import Path
from typing import NamedTuple

from manual import CONDITIONS, build_reference

SHEET_SHA256 = "73a6e03833ce50f6b4bfb06bf6e5592efee1bf8d97427be5b3d3d72b7bec23e5"
ILLEGAL = ("illegal", "-", "-")
LINE_A = ("linea", "imm12", "-")
LINE_F = ("linef", "imm12", "-")


class Row(NamedTuple):
    value: int
    mask: int
    sizes: str
    extra: str


def expand_opcode_mask(value, mask):
    if value & ~mask:
        raise ValueError(f"Value {value:04x} outside mask {mask:04x}")
    free = 0
    while True:
        yield value | free
        free = ((free | mask) + 1) & (0xFFFF ^ mask)
        if not free:
            return


def check_legends(words):
    """Check the addressing, size and condition keys beside the two opcode columns."""

    def field(row, start, end):
        return "".join(
            token
            for x, y, token in sorted(words)
            if abs(y - 107.12 - 8.16 * row) < 1.2 and start < x < end
        )

    for row, mode in enumerate([0, 1, 2, 3, 4, 5, 6, 58, 59, 56, 57, 60]):
        expected = f"{mode:03b}reg" if mode < 7 else f"{mode:06b}"
        if field(row, 735, 800) != expected:
            raise ValueError(f"EA legend row {row}")
    for row, expected in enumerate(["0001", "01011", "10110"], 14):
        if field(row, 675, 730) != expected:
            raise ValueError(f"Size legend row {row}")
    for index, condition in enumerate(CONDITIONS):
        if field(19 + index, 650, 730) != condition.upper() + f"{index:04b}":
            raise ValueError(f"Condition legend row {index}")


def read_sheet(path):
    if sha256(path.read_bytes()).hexdigest() != SHEET_SHA256:
        raise ValueError("Expected GoldenCrystal v2.3 with the reviewed page geometry")
    xml = subprocess.check_output(["pdftotext", "-bbox", str(path), "-"])
    words = [
        (float(word.get("xMin")), float(word.get("yMin")), word.text)
        for word in ET.fromstring(xml).iterfind(".//{*}word")
    ]
    check_legends(words)
    rows = {}
    # Coordinates in PDF points. A variable field may span multiple bit cells.
    for left in (122.16, 401.09):
        for number in range(44):
            cells = sorted(
                (x - left, token) for x, y, token in words if abs(y - 107.12 - 8.16 * number) < 1.2
            )
            name = " ".join(token for x, token in cells if -94 < x < -41)
            sizes = "".join(token.lower() for x, token in cells if -41 < x < -1)
            extra = "".join(token for x, token in cells if 155 < x < 178)
            value = 0
            mask = 0
            for x, token in cells:
                if not -1 < x < 151 or token not in ("0", "1"):
                    continue
                column = round(x / 9.96)
                bit = 1 << (15 - column)
                if abs(x - column * 9.96) > 0.5 or mask & bit:
                    raise ValueError(f"Misaligned bit in {name}")
                mask |= bit
                value |= int(token) * bit
            if name in ("BTST", "BCHG", "BCLR", "BSET"):
                name += " dynamic" if value & 0x100 else " static"
            if name in ("ASd", "LSd", "ROd", "ROXd"):
                name += " memory" if value & 0xC0 == 0xC0 else " register"
            if not name or name in rows or not mask:
                raise ValueError(f"Unexpected sheet row {name!r}")
            rows[name] = Row(value, mask, sizes, extra)
    return rows


def read_mame_decoder(directory):
    # Resolve each actual C++ dispatch state through the ordered .lst file,
    # checking the generator's three special cases and every mask/value pair.
    listing = (directory / "m68000.lst").read_text().splitlines()
    entries = []
    special = {}
    for line in listing:
        value, mask, op, first, second = line.split()
        key = int(value, 16), int(mask, 16)
        if key[0] in (0x4AFC, 0xA000, 0xF000):
            special[key] = (op, first, second)
        else:
            entries.append((key, (op, first, second)))
    if special != {(0x4AFC, 0xFFFF): ILLEGAL, (0xA000, 0xF000): LINE_A, (0xF000, 0xF000): LINE_F}:
        raise ValueError("Unexpected exception entries")

    decoder_source = (directory / "m68000-decode.cpp").read_text()
    packed = re.findall(r"\{ 0x(\w+), 0x(\w+),\s+(\w+) \}", decoder_source)
    if len(packed) != len(entries) + 2:
        raise ValueError("Incomplete packed decoder")
    table = {}
    for index, (value, mask, state) in enumerate(packed):
        key = int(value, 16), int(mask, 16)
        if index < len(entries):
            expected, form = entries[index]
            if key != expected or int(state) != index + 10:
                raise ValueError(f"Packed state {state} disagrees with listing")
        else:
            form = {"S_LINEA": LINE_A, "S_LINEF": LINE_F}[state]
        for word in expand_opcode_mask(*key):
            # init_decode_table keeps the first match. Only displacement zero
            # has both a specific branch entry and a generic byte entry.
            if word in table and not (
                word & 0xF0FF == 0x6000
                and table[word] == (form[0], "rel16", "-")
                and form[1] == "rel8"
            ):
                raise ValueError(f"Unexpected MAME collision at {word:04x}")
            table.setdefault(word, form)
    return table


def decode_sheet_size(row, word):
    # Select the size from the sheet's three S legends, or an implicit field.
    if row in ("MOVE", "MOVEA"):
        return "-blw"[word >> 12 & 3]
    if row in ("MOVEP", "MOVEM", "EXT"):
        return "wl"[word >> 6 & 1]
    if row in ("ADDA", "SUBA", "CMPA"):
        return "wl"[word >> 8 & 1]
    if row in ("Bcc", "BRA", "BSR"):
        return "b" if word & 255 else "w"
    if row.endswith((" static", " dynamic")):
        return "l" if word & 63 < 8 else "b"
    if row.endswith(" memory"):
        return "w"
    return "bwl-"[word >> 6 & 3]


def index_sheet_rows(rows):
    matches = defaultdict(list)
    for name, row in rows.items():
        for word in expand_opcode_mask(row.value, row.mask):
            matches[word].append(name)

    return matches


def check_sheet_templates(rows, manual, matches):
    """Check both fixed and variable bits and compare each row's size legend."""
    sizes_by_row = defaultdict(set)
    variable_bits = Counter()
    totals = Counter()
    problems = defaultdict(list)
    errors = []
    for word, form in manual.items():
        name = form.row
        sizes_by_row[name].add(form.size)
        totals[name] += 1
        candidates = matches.get(word, [])
        if name not in candidates:
            errors.append(f"{word:04x} missing {name} in {candidates}")
            continue
        row = rows[name]
        variable_bits[name] |= word ^ row.value
        size = decode_sheet_size(name, word) if len(row.sizes) > 1 else row.sizes
        if size != form.size:
            problems[name, "size", size, form.size].append(word)
        if name.endswith(" dynamic") and row.extra == "BN":
            problems[name, "bit number", "BN", "Dn"].append(word)
    if set(sizes_by_row) != set(rows):
        errors.append(f"Row mismatch: {set(sizes_by_row) ^ set(rows)}")
    for name, row in rows.items():
        # Test the inverse too. Every wildcard must take both values in the
        # legal forms. Otherwise a too-broad template would escape detection.
        if variable_bits[name] != 0xFFFF ^ row.mask:
            errors.append(f"{name}: fixed bits disagree with manual projection")
        sizes = set(row.sizes) or {""}
        if sizes != sizes_by_row[name]:
            print(
                f"{name}: sheet {row.sizes}, manual {''.join(sorted(sizes_by_row[name]))}, "
                f"{totals[name]} words"
            )
            if not (
                name == "MOVE to CCR"
                and sizes == {"b"}
                and sizes_by_row[name] == {"w"}
                or name.endswith(" memory")
                and sizes == set("bwl")
                and sizes_by_row[name] == {"w"}
            ):
                errors.append(f"{name}: unexpected size legend")
    for key, words in sorted(problems.items()):
        print(*key, len(words), f"first {words[0]:04x}")
    known = {("MOVE to CCR", "size", "b", "w"): 53}
    for op in ("BTST", "BCHG", "BCLR", "BSET"):
        known[op + " dynamic", "bit number", "BN", "Dn"] = 424 if op == "BTST" else 400
    if {key: len(words) for key, words in problems.items()} != known:
        errors.append("Unexpected annotation differences")
    return errors


def expected_dispatch(word, form):
    if form:
        dispatch = (form.instruction, form.first, form.second)
        return dispatch, "named ILLEGAL" if dispatch == ILLEGAL else "ordinary"
    if word >> 12 == 10:
        return LINE_A, "linea"
    if word >> 12 == 15:
        return LINE_F, "linef"
    return ILLEGAL, "unassigned"


def compare_decoders(rows, manual, mame):
    matches = index_sheet_rows(rows)
    errors = check_sheet_templates(rows, manual, matches)
    counts = Counter()
    for word in range(65536):
        candidates = matches.get(word, [])
        form = manual.get(word)
        expected, category = expected_dispatch(word, form)
        counts[category] += 1
        if candidates and not form:
            counts["raw matches outside named encodings"] += 1
        if len(candidates) > 1 and expected != ILLEGAL:
            counts["ambiguous raw ordinary matches"] += 1
        actual = mame.get(word, ILLEGAL)
        if expected != actual:
            errors.append(f"{word:04x} manual {expected} MAME {actual}")
    print(f"{len(rows)} rows, {len(matches)} raw matches, {len(manual)} named words")
    for label, count in sorted(counts.items()):
        print(f"{label}: {count}")
    for error in errors[:20]:
        print(error)
    print(f"Unexpected differences: {len(errors)}")
    return errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sheet", type=Path)
    parser.add_argument("mame", type=Path, help="MAME source root")
    args = parser.parse_args()
    errors = compare_decoders(
        read_sheet(args.sheet),
        build_reference(),
        read_mame_decoder(args.mame / "src/devices/cpu/m68000"),
    )
    raise SystemExit(bool(errors))
