#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Estimate exposure to selected 68000 discrepancies in sized ELF functions."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess


def Dump(path, *options):
    return subprocess.check_output(['m68k-linux-gnu-objdump', *options, path], text=True)


def Scan(path):
    # Restrict a linear sweep to sized functions. Embedded data and jump
    # tables can still decode as opcodes, and unsized assembly is omitted.
    addresses = set()
    for line in Dump(path, '-t').splitlines():
        fields = line.split()
        if len(fields) >= 6 and fields[2] == 'F':
            start = int(fields[0], 16)
            size = int(fields[4], 16)
            addresses.update((fields[3], address) for address in range(start, start + size, 2))

    counts = Counter()
    section = ''
    for line in Dump(path, '-d', '-m', 'm68k:68000', '--insn-width=12').splitlines():
        if line.startswith('Disassembly of section '):
            section = line.split()[-1][:-1]
        fields = line.split('\t')
        if len(fields) < 3 or (section, int(fields[0].strip(' :'), 16)) not in addresses:
            continue
        words = fields[1].split()
        if not words or len(words[0]) != 4:
            continue
        op = int(words[0], 16)
        counts['sites'] += 1
        counts['unlkSP'] += op == 0x4e5f
        counts['unlkFP'] += op == 0x4e5e
        counts['jsrSP'] += op == 0x4e97
        counts['division'] += op & 0xf0c0 == 0x80c0
        counts['decimal'] += op & 0xf1f0 in (0xc100, 0x8100) or op & 0xffc0 == 0x4800
        counts['shifts'] += op & 0xffc0 in (0xe0c0, 0xe1c0, 0xe2c0)
        if op & 0xf1f8 in (0xd108, 0x9108):
            counts['extendSP'] += (op & 7) == 7 or (op >> 9 & 7) == 7
        if op & 0xffb8 == 0x48a0 and len(words) > 1:
            counts['movemSelf'] += bool(int(words[1], 16) & (128 >> (op & 7)))
    return counts


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    args = parser.parse_args()
    total = Counter()
    for path in sorted(args.folder.rglob('*.elf')):
        counts = Scan(path)
        print(path.relative_to(args.folder), dict(counts))
        total.update(counts)
    if not total['sites']:
        parser.error('no sized functions found')
    print('Total', dict(total))


if __name__ == '__main__':
    Main()
