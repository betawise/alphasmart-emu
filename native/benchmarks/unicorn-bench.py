#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Time identical flat 68000 programs. Unicorn runs outside the emulator."""
import argparse
from pathlib import Path
import statistics
import struct
import subprocess
import tempfile
import time

import unicorn as uc
from unicorn import m68k_const as reg

CODE = 0x1000
INPUT = 0x100000
OUTPUT = 0x800000
SIZE = 1 << 24


def Programs(work, prefix):
    # ROL.L #3,D0 / ADD.L D1,D0 / SUBQ.L #1,D1 / BNE.W
    loop = bytes.fromhex('e798 d081 5381 6600 fff8')
    count = 2_000_000
    value = 0x35
    for i in range(count, 0, -1):
        value = (((value << 3) | (value >> 29)) + i) & 0xffffffff
    yield 'rotate', loop, CODE + len(loop), count, b'', value, bytes(count)

    # Zero-extend each input byte, accumulate, XOR with the low sum byte
    # and write it to the output buffer. D1 counts down to zero.
    loop = bytes.fromhex('7400 1418 d082 b102 12c2 5381 66f4')
    data = bytes(range(256)) * 4096
    output = bytearray()
    value = 0x35
    for byte in data:
        value += byte
        output.append((value ^ byte) & 255)
    yield 'memory', loop, CODE + len(loop), len(data), data, value, output

    if prefix:
        source = Path(__file__).with_name('float-loop.S').resolve()
        subprocess.run([prefix + 'gcc', '-m68000', '-nostdlib', '-Wl,-Ttext=0x1000',
                        source, '-lgcc', '-o', 'float.elf'], cwd=work, check=True)
        subprocess.run([prefix + 'objcopy', '-O', 'binary', 'float.elf', 'float.bin'],
                       cwd=work, check=True)
        symbols = subprocess.check_output([prefix + 'nm', 'float.elf'], cwd=work, text=True)
        end = next(int(line.split()[0], 16) for line in symbols.splitlines()
                   if line.endswith(' T finished'))
        count = 32768
        result = int.from_bytes(struct.pack('>f', 1.5 * count), 'big')
        yield 'float', (work / 'float.bin').read_bytes(), end, count, b'', result, bytes(count)


def Unicorn(image, end, count):
    cpu = uc.Uc(uc.UC_ARCH_M68K, uc.UC_MODE_BIG_ENDIAN)
    cpu.ctl_set_cpu_model(reg.UC_CPU_M68K_M68000)
    cpu.mem_map(0, SIZE)
    cpu.mem_write(0, image)
    cpu.reg_write(reg.UC_M68K_REG_SR, 0x2700)
    cpu.reg_write(reg.UC_M68K_REG_A7, 0xff0000)
    cpu.reg_write(reg.UC_M68K_REG_D0, 0x35)
    cpu.reg_write(reg.UC_M68K_REG_D1, count)
    cpu.reg_write(reg.UC_M68K_REG_A0, INPUT)
    cpu.reg_write(reg.UC_M68K_REG_A1, OUTPUT)
    start = time.perf_counter()
    cpu.emu_start(CODE, end, timeout=10_000_000)
    seconds = time.perf_counter() - start
    if cpu.reg_read(reg.UC_M68K_REG_PC) != end:
        raise RuntimeError('Unicorn did not reach the exit PC')
    return (seconds, cpu.reg_read(reg.UC_M68K_REG_D0), cpu.reg_read(reg.UC_M68K_REG_D1),
            cpu.mem_read(OUTPUT, count))


def Moira(binary, path, end, count):
    line, output = subprocess.check_output([binary, path, str(end), str(count)],
                                           timeout=30).split(b'\n', 1)
    seconds, result, counter = line.split()
    return float(seconds), int(result), int(counter), output


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--cross', help='absolute m68k-elf- prefix for the optional libgcc loop')
    parser.add_argument('--trials', type=int, default=9)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error('trials must be positive')
    print('Unicorn', uc.__version__)
    with tempfile.TemporaryDirectory(prefix='flat-') as directory:
        work = Path(directory)
        path = work / 'memory'
        for name, code, end, count, data, result, output in Programs(work, args.cross):
            image = bytearray(SIZE)
            image[CODE:CODE + len(code)] = code
            image[INPUT:INPUT + len(data)] = data
            image = bytes(image)
            path.write_bytes(image)
            times = {'Moira': [], 'Unicorn': []}
            for trial in range(args.trials):
                for core in (reversed(times) if trial % 2 else times):
                    if core == 'Moira':
                        sample = Moira(args.binary, path, end, count)
                    else:
                        sample = Unicorn(image, end, count)
                    if sample[1:] != (result, 0, output):
                        raise ValueError(f'{name} {core} incorrect result or memory')
                    times[core].append(sample[0])
            for core, samples in times.items():
                print(f'{name} {core} {statistics.median(samples):.6f}s', flush=True)


if __name__ == '__main__':
    Main()
