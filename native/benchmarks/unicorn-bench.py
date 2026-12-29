#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Time identical flat 68000 programs. Unicorn runs outside the emulator."""
import argparse
from pathlib import Path
import statistics
import struct
import subprocess
import sys
import tempfile
import time

import unicorn as uc
from unicorn import m68k_const as reg

CODE = 0x1000
INPUT = 0x100000
OUTPUT = 0x800000
SIZE = 1 << 24


def Programs(work, prefix, memory):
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

    if memory:
        # Move just the source by four 4 KiB pages. Keep the loop and oracle.
        shifted = bytes.fromhex('207c 00104000') + loop
        yield 'shifted', shifted, CODE + len(shifted), len(data), bytes(0x4000) + data, value, output
        yield from Memory(data)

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


def Engine(size, mode):
    cpu = uc.Uc(uc.UC_ARCH_M68K, uc.UC_MODE_BIG_ENDIAN)
    cpu.ctl_set_cpu_model(reg.UC_CPU_M68K_M68000)
    cpu.mem_map(0, size)
    if mode != 'Unicorn':
        cpu.ctl_set_tlb_mode(uc.UC_TLB_VIRTUAL)
    if mode == 'split':
        # For these flat fixtures only. Code is below 128 KiB. Keep the
        # stack and other data pages readable and writable on each fill.
        def Fill(engine, address, access, entry, context):
            entry.paddr = address
            entry.perms = uc.UC_PROT_ALL if address < 0x20000 else uc.UC_PROT_READ | uc.UC_PROT_WRITE
            return True
        cpu.hook_add(uc.UC_HOOK_TLB_FILL, Fill)
    if mode == 'hook':
        # No guest access reaches this simulated peripheral range.
        def Unexpected(*args):
            raise RuntimeError('unexpected peripheral access')
        cpu.hook_add(uc.UC_HOOK_MEM_READ | uc.UC_HOOK_MEM_WRITE, Unexpected,
                     begin=0x2000000, end=0x20000ff)
    return cpu


def Unicorn(image, end, count, mode='Unicorn'):
    cpu = Engine(SIZE, mode)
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


def RunImage(ram, entry, stop, a5, stack, mode):
    # Match tests/moira/runner.cpp, including callee-saved sentinels.
    cpu = Engine(len(ram), mode)
    cpu.mem_write(0, bytes(ram))
    cpu.reg_write(reg.UC_M68K_REG_SR, 0x2700)
    for i in range(2, 8):
        cpu.reg_write(reg.UC_M68K_REG_D0 + i, 0x12340000 + i)
        if i < 7:
            cpu.reg_write(reg.UC_M68K_REG_A0 + i, 0x56780000 + i)
    cpu.reg_write(reg.UC_M68K_REG_A7, stack)
    cpu.reg_write(reg.UC_M68K_REG_A5, a5)
    cpu.emu_start(entry, stop, timeout=5_000_000)
    data, address = (tuple(cpu.reg_read(base + i) for i in range(8))
                     for base in (reg.UC_M68K_REG_D0, reg.UC_M68K_REG_A0))
    if cpu.reg_read(reg.UC_M68K_REG_PC) != stop:
        raise RuntimeError(f'{mode} did not reach the return address')
    return cpu.mem_read(0, len(ram)), data, address


def Matrix(work, check):
    # Apply the independent oracle to each CPU. It masks undefined CCR bits.
    matrix = check.matrix
    libgcc = subprocess.check_output([check.CROSS + 'gcc', '-print-libgcc-file-name'],
                                      text=True).strip()
    code, inputs, stop, expected = matrix.build(work, Path(libgcc))
    ram = bytearray(check.RAM_SIZE)
    ram[matrix.CODE:matrix.CODE + len(code)] = code
    ram[matrix.INPUT:matrix.INPUT + len(inputs)] = inputs
    end = matrix.OUTPUT + 6 * len(expected)
    struct.pack_into('>II', ram, 0, matrix.STACK, matrix.CODE)
    for mode in ('Moira', 'Unicorn', 'split'):
        if mode == 'Moira':
            state = check.execute(ram, matrix.CODE, stop)
        else:
            state = RunImage(ram, matrix.CODE, stop, 0, matrix.STACK, mode)
        output, _, address = state
        if address[7] != matrix.STACK or address[3] != end:
            raise RuntimeError(f'{mode} matrix stack or output pointer mismatch')
        if matrix.compare(mode, output[matrix.OUTPUT:end], expected):
            raise RuntimeError(f'{mode} matrix mismatch')


def Runtime(work, root):
    # Use BetaWise's compiler flags, ELF loader, A5 setup and assertions.
    # Capture the call at the runner boundary, without changing the test.
    sys.path.insert(0, str(root / 'tests/moira'))
    import check
    if not __debug__:
        raise RuntimeError('BetaWise requires Python assertions')
    Matrix(work, check)
    original = check.execute
    captured = []

    def Compare(ram, entry, stop, a5=0):
        expected = original(ram, entry, stop, a5)
        for mode in ('Unicorn', 'virtual', 'split'):
            if RunImage(ram, entry, stop, a5, check.matrix.STACK, mode) != expected:
                raise RuntimeError(f'{mode} runtime state mismatch')
        captured.append((ram, entry, a5))
        return expected

    source = root / 'tests/toolchain/runtime-smoke.c'
    check.execute = Compare
    try:
        check.check_function(work, 'runtime_smoke', [source])
        # Additional timing control. Preserve the floating-point expressions
        # verbatim and skip only the four leading integer groups.
        text = source.read_text()
        first = text.index('    if (a * b')
        floating = text.index('    if (f + g', first)
        subset = work / 'float-only.c'
        subset.write_text(text[:first] + text[floating:])
        check.check_function(work, 'runtime_smoke', [subset])
    finally:
        check.execute = original
    print('Matched runtime RAM and all D/A registers in three Unicorn modes')
    for name, (ram, entry, a5) in zip(('runtime', 'fp-only'), captured, strict=True):
        for count in (1, 512):
            yield Batch(name, ram, entry, a5, count, check.matrix.STACK)


def Batch(name, ram, entry, a5, count, stack):
    # Batch the same linked function to amortize translation. A7 points
    # just past the return slot before JSR. D7 is callee-saved. On failure
    # leave D0 and the remaining count visible to the host.
    code = struct.pack('>HIHIHIHI', 0x2e7c, stack + 4, 0x2a7c, a5,
                       0x2e3c, count, 0x4eb9, entry)
    code += bytes.fromhex('4a80 6604 5387 66f2 2207')
    ram[CODE:CODE + len(code)] = code
    return f'{name}-{count}', ram[CODE:], CODE + len(code), count, b'', 0, bytes(count)


def Memory(data):
    count = len(data)
    value = 0x35 + sum(data)
    # Isolate reads (sum) and writes (fill).
    for name, ops, result, output in [
            ('read', '7400 1418 d082 5381 66f8', value, bytes(count)),
            ('write', '12c0 5381 66fa', 0x35, bytes([0x35]) * count)]:
        code = bytes.fromhex(ops)
        yield name, code, CODE + len(code), count, data, result, output


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--cross', help='absolute m68k-elf- prefix for the optional libgcc loop')
    parser.add_argument('--trials', type=int, default=9)
    parser.add_argument('--betawise', type=Path, help='run the built BetaWise runtime suite')
    parser.add_argument('--memory', action='store_true', help='isolate memory and TLB costs')
    args = parser.parse_args()
    if args.trials < 1:
        parser.error('trials must be positive')
    print('Unicorn', uc.__version__)
    with tempfile.TemporaryDirectory(prefix='flat-') as directory:
        work = Path(directory)
        path = work / 'memory'
        programs = list(Programs(work, args.cross, args.memory))
        if args.betawise:
            programs.extend(Runtime(work, args.betawise.resolve()))
        for name, code, end, count, data, result, output in programs:
            image = bytearray(SIZE)
            image[CODE:CODE + len(code)] = code
            image[INPUT:INPUT + len(data)] = data
            image = bytes(image)
            path.write_bytes(image)
            times = {'Moira': [], 'Unicorn': []}
            if args.memory:
                times.update(virtual=[], split=[], hook=[])
            for trial in range(args.trials):
                names = list(times)
                offset = trial % len(names)
                order = names[offset:] + names[:offset]
                for core in (reversed(order) if len(names) > 2 and trial % 2 else order):
                    if core == 'Moira':
                        sample = Moira(args.binary, path, end, count)
                    else:
                        sample = Unicorn(image, end, count, core)
                    if sample[1:] != (result, 0, output):
                        raise ValueError(f'{name} {core} incorrect result or memory')
                    times[core].append(sample[0])
            for core, samples in times.items():
                print(f'{name} {core} {statistics.median(samples):.6f}s', flush=True)


if __name__ == '__main__':
    Main()
