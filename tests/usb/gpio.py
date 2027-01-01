#!/usr/bin/env python3
"""Check AS3000 CPU GPIO and D11 I2C through the packet socket, without ROM patches."""
import argparse
import asyncio
import importlib.util
import os
from pathlib import Path
import socket
import subprocess
import tempfile


async def exercise(out, process, port, bridge):
    async def wait(name):
        while not (out/name).exists():
            if process.poll() is not None or (out/'failed').exists():
                raise RuntimeError('Emulator failed before '+name)
            await asyncio.sleep(.01)
    async with asyncio.timeout(60):
        await wait('ready')
        reader, writer = await asyncio.open_connection('127.0.0.1', port)
        chip = bridge.Chip(reader, writer)
        try:
            await chip.request(7)  # power only: no fabricated reset interrupt
            (out/'configure').touch()
            await wait('configured')
            assert await chip.state() == bytes([1, 1, 2, 0x85])
            await chip.request(2)
            assert await chip.state() == bytes([1, 1, 0, 0])
            (out/'check').touch()
            await wait('passed')
            assert await chip.state() == bytes([1, 1, 2, 0x85])
            print('PASS CPU GPIO: direction/data/select, SDA pin readback and D11 I2C/reset interrupt')
        finally:
            (out/'exit').touch()
            writer.close()
            await writer.wait_closed()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--mame', type=Path, required=True)
    ap.add_argument('--moira', type=Path)
    ap.add_argument('--rompath', type=Path, required=True)
    args = ap.parse_args()
    root = Path(os.environ['MAME_SOURCE_ROOT']).resolve()
    spec = importlib.util.spec_from_file_location('bridge', root/'scripts/alphasmart/usbip.py')
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    for runner in (args.mame, args.moira):
        if runner is not None:
            run(runner, args.rompath, bridge)
    return 0


def run(runner, rompath, bridge):
    with socket.socket() as reserve:
        reserve.bind(('127.0.0.1', 0))
        port = reserve.getsockname()[1]
    with tempfile.TemporaryDirectory(prefix='as3000-gpio-') as directory:
        out = Path(directory)
        command = [str(runner.resolve()), 'asma3k', '-noreadconfig', '-rompath', str(rompath.resolve()),
                   '-nvram_directory', str(out/'nvram'), '-cfg_directory', str(out/'cfg'),
                   '-snapshot_directory', str(out/'snap'), '-video', 'none', '-sound', 'none',
                   '-skip_gameinfo', '-seconds_to_run', '60', '-autoboot_delay', '0',
                   '-autoboot_script', str(Path(__file__).with_suffix('.lua').resolve()),
                   '-usb', f'socket.127.0.0.1:{port}']
        print(f'Testing {runner}', flush=True)
        with (out/'emulator.log').open('w') as log:
            process = subprocess.Popen(command, cwd=out, stdout=log, stderr=subprocess.STDOUT,
                                       env={**os.environ, 'SDL_VIDEODRIVER': 'dummy'})
            try:
                asyncio.run(exercise(out, process, port, bridge))
                process.wait(timeout=5)
                assert process.returncode == 0
            except BaseException:
                print((out/'emulator.log').read_text(errors='replace')[-6000:])
                raise
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)


if __name__ == '__main__':
    raise SystemExit(main())
