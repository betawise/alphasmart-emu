#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare two headless Linux runners using a disposable AlphaWord session."""
import argparse
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import sys
import tempfile
from model_ids import MODELS, MAME_IDS, model_id

HERE = Path(__file__).resolve().parent
MAME = HERE.parents[1] / 'mame'


def prepare(work, model, firmware, session):
    model = model_id(model)
    neo = model != '3000'
    system = MAME_IDS[model]
    roms = work / 'roms' / system
    nvram = work / 'nvram' / system
    for folder in (roms, nvram, work / 'cfg'):
        folder.mkdir(parents=True)

    raw = session.read_bytes()
    ram_size = 0x80000 if neo else 0x40000
    flash_size = {"Neo": 0x200000, "Neo2": 0x400000, "3000": 0x100000}[model]
    if raw[:4] != b'ASM1' or len(raw) != 12 + ram_size + flash_size:
        raise ValueError('Wrong session type or size')
    ram = bytearray(raw[12:12 + ram_size])
    if neo:
        # System 3.15 checks this word before rebuilding the applet directory.
        # Do not change it. Both emulators must see the original saved RAM.
        marker = int.from_bytes(ram[0x35f8:0x35fa], 'big')
        state = 'directory ready' if marker == 0x2675 else 'directory rebuild pending'
        print(f'Neo 3.15 {state} (RAM 0x35f8 = {marker:#06x})', flush=True)
        for name in ('smallos3kneorom.os3kos', 'os3kneorom.os3kos'):
            source = firmware / name
            destination = name
            if model == 'Neo' and name.startswith('small'):
                destination = 'smallos3kneorom-2005.os3kos'
                if not source.exists():
                    source = firmware / destination
            shutil.copyfile(source, roms / destination)
        if model == 'Neo2':
            (work / 'cfg/asmaneo2.cfg').write_text(
                '<mameconfig version="10"><system name="asmaneo2"><input>'
                '<port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" />'
                '</input></system></mameconfig>')
    else:
        # MAME's AS3000 SRAM is a native uint16_t share. Flash is byte-wide.
        if sys.byteorder == 'little':
            ram[1::2], ram[::2] = ram[::2], ram[1::2]
        for name in ('smallos3krom.os3kos', 'os3krom.os3kos'):
            shutil.copyfile(firmware / name, roms / name)
        font = firmware / 'ks0066_f05.bin'
        if not font.exists():
            font = firmware.parent / 'ks0066/ks0066_f05.bin'
        (work / 'roms/ks0066').mkdir()
        shutil.copyfile(font, work / 'roms/ks0066/ks0066_f05.bin')
    (nvram / ('ramnv' if neo else 'nvram')).write_bytes(ram)
    (nvram / ('flashnv' if neo else 'flash_micron')).write_bytes(raw[12 + ram_size:])
    return system


def measure(work, command):
    report = work / 'time.txt'
    result = subprocess.run(
        ['/usr/bin/time', '-o', report, '-f', '%e %U %S %M', *command],
        cwd=work, env=dict(os.environ, SDL_VIDEODRIVER='dummy', HOME=str(work)),
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120, text=True)
    if result.returncode or result.stdout.splitlines().count('Verified 30 keystrokes') != 1:
        raise RuntimeError(result.stdout[-1500:])
    seconds, user, system, rss = map(float, report.read_text().split())
    return seconds, user + system, rss / 1024


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('model', type=model_id, choices=MODELS)
    parser.add_argument('firmware', type=Path)
    parser.add_argument('session', type=Path)
    parser.add_argument('--acceptance', type=Path, default=HERE / 'build/acceptance')
    parser.add_argument('--mame', type=Path, default=MAME / 'mame')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='alphasmart-bench-') as tmp:
        work = Path(tmp)
        system = prepare(work, args.model, args.firmware, args.session)
        commands = {
            'AlphaSmart Emulator': [args.acceptance.resolve(), args.model, args.firmware.resolve(),
                      '--benchmark', args.session.resolve()],
            'MAME': [args.mame.resolve(), system, '-noreadconfig', '-rompath', work / 'roms',
                     '-bench', '30', '-nonvram_save', '-skip_gameinfo',
                     '-autoboot_delay', '0', '-autoboot_script', HERE / 'benchmark.lua'],
        }
        samples = {name: [] for name in commands}
        for trial in range(3):
            for name in (reversed(commands) if trial % 2 else commands):
                sample = measure(work, commands[name])
                samples[name].append(sample)
                wall, cpu, rss = sample
                print(f'{name} {wall:.2f}s wall, {cpu:.2f}s CPU, {rss:.1f} MiB peak RSS',
                      flush=True)
        for name, runs in samples.items():
            wall, cpu, rss = map(statistics.median, zip(*runs))
            print(f'{name} median {30/wall:.2f}x real time, {wall:.2f}s wall, '
                  f'{cpu:.2f}s CPU, {rss:.1f} MiB peak RSS')


if __name__ == '__main__':
    main()
