#!/usr/bin/env python3
"""Test real MC68328 and MC68EZ328 CPU GPIO registers and board pin callbacks."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

CASES=[('palmiii','3.3e','mc68328','palmos33-en-iii.rom','e4626f1d33eca8368284d906b2152dcd28b71bbd'),
       ('palmiiic','4.0e','mc68ez328','palmiiic40-en.rom','54321dcaedcc80de57a819cfd599d8d1b2e26eeb'),
       ('palmm100','3.51e','mc68ez328','palmm100-351-en.rom','c46248d6f05cb2f4337985610cedfbdc12ac47cf')]


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--mame',type=Path,required=True)
    ap.add_argument('--rompath',type=Path,required=True)
    ap.add_argument('--firmware', action='store_true', help='check stock m100 hardware-ID release after boot')
    args=ap.parse_args()
    cases=[case for case in CASES if case[0]=='palmm100'] if args.firmware else CASES
    for system,bios,cpu,name,digest in cases:
        rom=args.rompath/system/name
        if hashlib.sha1(rom.read_bytes()).hexdigest()!=digest:
            raise ValueError('Unexpected Palm firmware: '+str(rom))
        with tempfile.TemporaryDirectory(prefix='gpio-'+system+'-') as td:
            run=Path(td)
            cmd=[str(args.mame.resolve()),system,'-bios',bios,'-rompath',str(args.rompath.resolve()),
                 '-noreadconfig','-skip_gameinfo','-video','none','-sound','none','-nothrottle',
                 '-nvram_directory',str(run/'nvram'),'-cfg_directory',str(run/'cfg'),
                 '-snapshot_directory',str(run/'snap'),'-autoboot_delay','0',
                 '-autoboot_script',str(Path(__file__).with_name('gpio-firmware.lua').resolve() if args.firmware else Path(__file__).with_suffix('.lua').resolve()),'-seconds_to_run','25' if args.firmware else '3']
            result=subprocess.run(cmd,cwd=run,env={**os.environ,'SDL_VIDEODRIVER':'dummy','GPIO_CPU':cpu,'GPIO_SYSTEM':system},
                                  text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90 if args.firmware else 30)
            expected='PASS stock m100 GPIO:' if args.firmware else 'PASS native GPIO '+cpu+':'
            if result.returncode or expected not in result.stdout or 'FAIL ' in result.stdout:
                print(result.stdout)
                raise RuntimeError(system+' native GPIO test failed')
            print(next(line for line in result.stdout.splitlines() if line.startswith(expected)))
    return 0


if __name__=='__main__':
    raise SystemExit(main())
