#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the headless Neo with original System 3.15 and AlphaWord Plus."""
import argparse
import hashlib
import json
import os
import shutil
import struct
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image

WORKSPACE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(WORKSPACE / 'betawise/tests/mame/asneo'))
from screen_bitmap import compare

INPUTS = {
    'smallos3kneorom.os3kos': '6402c40878ba28747642ce474361b1596555b2a1f137db79c7ea8bb5b35a9523',
    'os3kneorom.os3kos': '32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0',
    'alphawordplus.os3kapp': 'a8ae516734a0e0b2e19d51ffb7dff3893074ca733fa40207cbff7ead1433f29e',
}
FLAGS = ('m_start_line', 'm_display_on', 'm_adc', 'm_com_reverse',
         'm_reverse', 'm_all_points', 'm_reset')


def reference(system, text, destination):
    # The first transfer starts at 0x410000. System's default face is fixed
    # 6x16, each glyph stored as two bands of six vertical bytes.
    descriptor = system[0x3af8e:0x3af9e]
    if descriptor != bytes.fromhex('10060c0000000000000000000044a38e'):
        raise ValueError('unexpected font profile')
    image = Image.new('1', (264, 65), 1)
    for index, character in enumerate(text):
        start = 0x3a38e + ord(character) * 12
        for y in range(16):
            for x in range(6):
                if system[start + y // 8 * 6 + x] & (1 << (y % 8)):
                    image.putpixel((index * 6 + x, y), 0)
    image.save(destination)


def record(raw, destination):
    # Same field order as NeoLCD.lua's refresh() signature.
    if len(raw) != 3 * 2 * (1188 + len(FLAGS)):
        raise ValueError('incomplete controller record')
    samples = []
    offset = 0
    for _ in range(3):
        controllers = []
        for _ in range(2):
            state = {'ram': raw[offset:offset + 1188].hex()}
            offset += 1188
            state.update(zip(FLAGS, raw[offset:offset + len(FLAGS)]))
            offset += len(FLAGS)
            controllers.append(state)
        samples.append({'controllers': controllers})
    destination.write_text(json.dumps({'format': 'neo-lcd-v1', 'samples': samples}))


def replay(work, firmware, binary, text):
    roms = work / 'roms/asmaneo2'
    nvram = work / 'nvram/asmaneo2'
    config = work / 'cfg'
    for path in (roms, nvram, config):
        path.mkdir(parents=True)
    small, system, applet = (firmware / name for name in INPUTS)
    for path in (small, system):
        shutil.copyfile(path, roms / path.name)
    flash = bytearray(b'\xff' * 0x400000)
    flash[:small.stat().st_size] = small.read_bytes()
    source = 0
    package = system.read_bytes()
    for pos in range(0x50, 0x70, 8):
        address, length = struct.unpack_from('>II', package, pos)
        if not address:
            break
        offset = address - 0x400000
        size = (length + 1023) & ~1023
        flash[offset:offset + size] = package[source:source + size]
        source += size
    flash[0x70000:0x70000 + applet.stat().st_size] = applet.read_bytes()
    (nvram / 'flashnv').write_bytes(flash)
    (config / 'asmaneo2.cfg').write_text(
        '<mameconfig version="10"><system name="asmaneo2"><input>'
        '<port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" />'
        '</input></system></mameconfig>')
    shutil.copyfile(WORKSPACE / 'betawise/tests/mame/asneo/NeoLCD.lua', work / 'NeoLCD.lua')
    (work / 'input.txt').write_text(text)
    script = Path(__file__).with_name('parity.lua').resolve()
    subprocess.run([binary.resolve(), 'asmaneo2', '-noreadconfig', '-rompath', work / 'roms',
                    '-video', 'none', '-sound', 'none', '-nothrottle', '-seconds_to_run', '36',
                    '-autoboot_delay', '0', '-autoboot_script', script],
                   env=dict(os.environ, SDL_VIDEODRIVER='dummy'), cwd=work,
                   check=True, timeout=90)
    capture = work / 'mame.lcd.json'
    compare([capture], work / 'font.png', work / 'mame', screen_size=(264, 65))
    if json.loads(capture.read_text()) != json.loads((work / 'neo.lcd.json').read_text()):
        raise ValueError('MAME and AlphaSmart Emulator controller RAM or flags differ')
    print('PASS MAME parity, exact controller RAM and flags')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--firmware', type=Path, default=WORKSPACE / 'Ghidra/Alphasmart Neo/SmartApplets')
    parser.add_argument('--text', default='hello from alphasmart emulator')
    parser.add_argument('--mame', type=Path)
    args = parser.parse_args()
    if not 1 <= len(args.text) <= 43 or set(args.text) - set('abcdefghijklmnopqrstuvwxyz '):
        parser.error('expected 1-43 lowercase letters or spaces')
    for name, digest in INPUTS.items():
        if hashlib.sha256((args.firmware / name).read_bytes()).hexdigest() != digest:
            raise ValueError(f'wrong firmware: {name}')
    with tempfile.TemporaryDirectory(prefix='neo-alphasmart-') as directory:
        work = Path(directory)
        expected = work / 'font.png'
        reference((args.firmware / 'os3kneorom.os3kos').read_bytes(), args.text, expected)
        raw = work / 'lcd'
        subprocess.run([args.binary.resolve(), args.firmware.resolve(), args.text, raw],
                       cwd=work, timeout=90, check=True)
        actual = work / 'neo.lcd.json'
        record(raw.read_bytes(), actual)
        compare([actual], expected, work / 'comparison', screen_size=(264, 65))
        print(f'PASS AlphaWord {args.text!r}, three stable samples, 264x65 exact')
        if args.mame:
            replay(work, args.firmware, args.mame, args.text)


if __name__ == '__main__':
    main()
