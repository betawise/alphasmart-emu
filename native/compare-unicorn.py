#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare AS3000 cold boot, keyboard frames and scheduling on two cores."""
import argparse
import os
from pathlib import Path
import resource
import statistics
import subprocess
import tempfile
import time

FRAME = 240 * 36
MODES = ('Moira', '0', '1', '128', '512', '4096')


def Run(work, binary, args, mode, stats=False):
    env = os.environ.copy()
    env.pop('UNICORN_STATS', None)
    if mode != 'Moira':
        env['UNICORN_BATCH'] = mode
    if stats:
        env['UNICORN_STATS'] = '1'
    return subprocess.check_output([binary, *args], cwd=work, env=env, timeout=60)


def CheckFrames(label, actual, expected, count):
    if len(actual) != count * FRAME or len(expected) != count * FRAME:
        raise ValueError(f'{label} incomplete frame sequence')
    for i in range(count):
        span = slice(i * FRAME, (i + 1) * FRAME)
        if actual[span] != expected[span]:
            raise ValueError(f'{label} frame {i} differs')


def CpuTime():
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return usage.ru_utime + usage.ru_stime


def Compare(work, build, roms, trials):
    media = ['as3000', roms]
    editor = work / 'fixture/editor'
    boot = [*media, '--boot-frames']
    replay = [*media, '--benchmark', editor]
    reference = Run(work, build / 'acceptance', boot, 'Moira')
    Run(work, build / 'acceptance', [*media, '--mame-fixture'], 'Moira')
    frames = Run(work, build / 'cpu-moira', [*media, editor], 'Moira')
    for mode in MODES[1:]:
        cold = Run(work, build / 'acceptance-unicorn', boot, mode)
        screen = Run(work, build / 'cpu-unicorn', [*media, editor], mode)
        CheckFrames(f'{mode} boot', cold, reference, 7)
        CheckFrames(f'{mode} editor', screen, frames, 31)
        print(f'Batch {mode} matched 38 frames', flush=True)
        Run(work, build / 'acceptance-unicorn', replay, mode, stats=True)

    for label, args in [('boot and reopen', boot), ('editor', replay)]:
        times = {mode: [] for mode in MODES}
        for trial in range(trials):
            index = (trial // 2) % len(MODES)
            order = MODES[index:] + MODES[:index]
            for mode in (reversed(order) if trial % 2 else order):
                binary = build / ('acceptance' if mode == 'Moira' else 'acceptance-unicorn')
                start = time.perf_counter()
                cpu = CpuTime()
                output = Run(work, binary, args, mode)
                times[mode].append((time.perf_counter() - start, CpuTime() - cpu))
                if args == boot:
                    CheckFrames(f'{mode} boot', output, reference, 7)
                elif output.strip() != b'Verified 30 keystrokes':
                    raise ValueError(f'{mode} missing keyboard verification')
        for mode, rows in times.items():
            wall, cpu = map(statistics.median, zip(*rows))
            print(f'{label} {mode}: {wall:.5f}s wall, {cpu:.5f}s CPU', flush=True)


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('as3000', type=Path)
    parser.add_argument('--trials', type=int, default=12)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error('trials must be positive')
    with tempfile.TemporaryDirectory(prefix='compare-unicorn-') as folder:
        Compare(Path(folder), args.build.resolve(), args.as3000.resolve(), args.trials)


if __name__ == '__main__':
    Main()
