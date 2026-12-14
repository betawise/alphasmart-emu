#!/usr/bin/env python3
"""Probe the real PLS1000 J/D keyboard wiring using a synthetic 68K idle ROM.

This validates board callbacks, not stock firmware compatibility. No private
ROM is needed: the temporary ROM contains only reset vectors and BRA.S *.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--mame', type=Path, required=True)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='pls1000-gpio-') as directory:
        run = Path(directory)
        romdir = run/'roms/pls1000'
        romdir.mkdir(parents=True)
        rom = bytearray(0x10000)
        struct.pack_into('>IIH', rom, 0, 0x208000, 8, 0x60fe)
        (romdir/'at27c512r.u2').write_bytes(rom)
        script = Path(__file__).with_suffix('.lua').resolve()
        command = [str(args.mame.resolve()), 'pls1000', '-rompath', str(run/'roms'),
                   '-noreadconfig', '-skip_gameinfo', '-video', 'none', '-sound', 'none',
                   '-nothrottle', '-autoboot_delay', '0', '-autoboot_script', str(script),
                   '-seconds_to_run', '3']
        result = subprocess.run(command, cwd=run, env={**os.environ, 'SDL_VIDEODRIVER':'dummy'},
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=30)
        expected = 'PASS PLS1000 synthetic-ROM GPIO: J selection/release and D keyboard input'
        if result.returncode or expected not in result.stdout or 'FAIL PLS1000' in result.stdout:
            print(result.stdout)
            raise RuntimeError('PLS1000 board GPIO probe failed')
        print(expected)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
