#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare the two headless builds with identical, disposable private inputs."""
import argparse
from pathlib import Path
import resource
import statistics
import subprocess
import tempfile
import time


def Run(work, *args):
    return subprocess.check_output(args, cwd=work, timeout=90)


def Measure(work, label, commands, trials):
    def CpuTime():
        usage = resource.getrusage(resource.RUSAGE_CHILDREN)
        return usage.ru_utime + usage.ru_stime

    results = {name: [] for name in commands}
    names = list(commands)
    for trial in range(trials):
        offset = trial % len(names)
        for name in names[offset:] + names[:offset]:
            start = time.monotonic()
            before = CpuTime()
            Run(work, *commands[name])
            results[name].append((time.monotonic() - start, CpuTime() - before))
    for name, values in results.items():
        wall, cpu = map(statistics.median, zip(*values))
        print(f'{label} {name}: {wall:.4f}s wall, {cpu:.4f}s CPU', flush=True)


def Compare(work, args, model, folder):
    neo = model == 'neo'
    ram = 0x80000 if neo else 0x40000
    frame = 264 * 65 if neo else 240 * 36
    runners = {'moira': args.build / 'acceptance', 'musashi': args.build / 'acceptance-musashi'}
    fixtures = {}
    for name, runner in runners.items():
        directory = work / model / name
        directory.mkdir(parents=True)
        Run(directory, runner, model, folder, '--mame-fixture')
        fixtures[name] = directory / 'fixture'
    # Only the immediate post-install checkpoint has known differences.
    # Never allow those through the subsequent reboot comparison.
    observed = {0x5d05} if neo else {0x435d, 0x43b5, 0x43d7}
    for stage in ('original', 'session', 'editor'):
        left, right = [(path / stage).read_bytes()[12:] for path in fixtures.values()]
        if len(left) != len(right) or left[ram:] != right[ram:]:
            raise ValueError(f'{model} {stage}: flash mismatch')
        differences = {i for i in range(ram) if left[i] != right[i]}
        offsets = [hex(i) for i in sorted(differences)[:8]]
        print(f'{model} {stage}: identical flash, {len(differences)} RAM differences {offsets}')
        allowed = observed if stage == 'session' else set()
        if differences - allowed:
            raise ValueError(f'{model} {stage}: unexpected RAM mismatch')
    session = fixtures['moira'] / 'editor'
    screens = [Run(work, args.build / ('cpu-' + name), model, folder, session)
               for name in runners]
    if any(len(data) != 31 * frame for data in screens):
        raise ValueError('incomplete frame sequence')
    different = [i for i in range(31) if
                 screens[0][i*frame:(i+1)*frame] != screens[1][i*frame:(i+1)*frame]]
    print(f'{model} differing full frames out of 31: {different}', flush=True)
    if different:
        raise ValueError('display mismatch')
    if args.baseline:
        runners['baseline'] = args.baseline
    Measure(work, model, {name: [runner, model, folder, '--benchmark', session]
                          for name, runner in runners.items()}, args.trials)


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('neo', type=Path)
    parser.add_argument('as3000', type=Path)
    parser.add_argument('--baseline', type=Path)
    parser.add_argument('--trials', type=int, default=9)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error('trials must be positive')
    args.build = args.build.resolve()
    if args.baseline:
        args.baseline = args.baseline.resolve()
    with tempfile.TemporaryDirectory(prefix='compare-cpus-') as tmp:
        work = Path(tmp)
        for model in ('neo', 'as3000'):
            Compare(work, args, model, getattr(args, model).resolve())
        Measure(work, 'loop', {name: [args.build / ('cpu-' + name), '--loop']
                               for name in ('moira', 'musashi')}, args.trials)


if __name__ == '__main__':
    Main()
