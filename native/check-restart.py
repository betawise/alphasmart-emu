#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Boot an applet installed by AlphaSmart Emulator in MAME and exercise the same applet."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from benchmark import prepare
from model_ids import MODELS, model_id


def replay(work, model, firmware, mame):
    system = prepare(work, model, firmware, work / 'fixture/session')
    command = [mame.resolve(), system, '-noreadconfig', '-rompath', work / 'roms',
               '-bench', '36', '-nonvram_save', '-skip_gameinfo', '-autoboot_delay', '0',
               '-autoboot_script', Path(__file__).resolve().with_name('restart.lua')]
    result = subprocess.run(command, cwd=work, timeout=100, check=True, text=True,
                            env=dict(os.environ, HOME=str(work), SDL_VIDEODRIVER='dummy'),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.stdout.splitlines().count('PASS Calculator restart') != 1:
        raise RuntimeError(result.stdout[-1600:])
    print(f'PASS {model} MAME reopened AlphaSmart Emulator storage and computed 123-45 = 78')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('acceptance', type=Path)
    parser.add_argument('model', type=model_id, choices=MODELS)
    parser.add_argument('firmware', type=Path)
    parser.add_argument('mame', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='restart-') as folder:
        work = Path(folder)
        subprocess.run([args.acceptance.resolve(), args.model, args.firmware.resolve(),
                        '--mame-fixture'], cwd=work, check=True, timeout=120)
        replay(work, args.model, args.firmware, args.mame)


if __name__ == '__main__':
    main()
