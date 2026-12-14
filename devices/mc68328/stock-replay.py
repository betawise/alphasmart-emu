#!/usr/bin/env python3
"""Replay private-ROM DragonBall smoke tests and prepare explicit screen review.

Completion is not UI acceptance. See STOCK_REPLAY.md for review criteria and
known baseline failures. No OCR/model inference or guest-memory writes occur.
"""
import argparse
import csv
import hashlib
import html
import json
import os
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

HERE = Path(__file__).resolve().parent
ROMS = {
    'palmm100': ('palmm100-351-en.rom', 0x200000, 'c46248d6f05cb2f4337985610cedfbdc12ac47cf'),
    'pls1000': ('at27c512r.u2', 0x10000, '7118108bd491434934910df072842d46a9ea6223'),
}
# MAME hash/pls1000_cart.xml. Images stay outside version control.
CARTRIDGES = {
    '501ebde60a26ebd179564492c859b127472d9f5c': 'Introduction to Algebra (v2.83)',
    'c755b373188c5a54ccc87a33993256bda3121e48': 'Capitalization (v2.83)',
    '9debe21f55ce1de33b14df33f44764b78dd287bd': 'Decimal Math (v2.83)',
    '7fb0790f05cd40e172135bb0e2fd987e7d6f501e': 'Punctuation (v2.90)',
    '1b84a8520a74570fabaefa8b594ecc48bb0e4a0b': 'Word Knowledge (v2.83)',
}
REVIEW = {
    'welcome': 'Setup welcome and stylus instructions are readable.',
    'calibration-instructions': 'Instructions explain the upcoming target calibration.',
    'first-target': 'Calibration target is at the upper left.',
    'second-target': 'Calibration target moved to the lower right.',
    'final-target': 'Final calibration target is near (80,60).',
    'preferences': 'Country, Set Time and Set Date controls are visible.',
    'setup-complete': 'Setup complete; Done and Basic Skills controls are visible.',
    'launcher': 'Application launcher is visible. Record whether physical app keys changed it.',
    'date-book': 'Date Book shows Jan 1, 00, the hourly grid and command buttons.',
    'details-dialog': 'Select Item dialog explains that a record must be selected.',
    'before-sleep': 'The same Date Book dialog is visible before power-off.',
    'display-off': 'Display is off, not just a cleared application region.',
    'wake-attempt': 'Power restores the pre-sleep application/dialog. Blank is a failure.',
    'early-startup': 'Diagnostic only: early PLS1000 startup can still be black.',
    'cartridge-prompt': 'BRAINCHILD title and turn-off/insert-cartridge prompt are readable.',
    'cartridge-startup': 'Identify the supplied cartridge and its initial lesson/menu screen.',
    'menu': 'Record the native Menu response and available lesson/navigation choices.',
    'answer-a': 'Record whether A selects an answer or menu item; verify displayed feedback.',
    'page-right': 'Record whether Page Right advances the lesson or page.',
    'answer-b': 'Record the B input response and displayed feedback.',
    'return-menu': 'Record whether Menu returns to the cartridge menu.',
}
CASES = ('m100-boot-input', 'm100-wake', 'pls1000-boot', 'pls1000-cart')


def verify_rom(rompath, system):
    name, size, digest = ROMS[system]
    path = rompath/system/name
    data = path.read_bytes()
    if len(data) != size or hashlib.sha1(data).hexdigest() != digest:
        raise ValueError('unexpected ROM identity: '+str(path))
    return {'file':name, 'size':size, 'sha1':digest}


def run_case(args, case, root):
    system = 'palmm100' if case.startswith('m100') else 'pls1000'
    identity = verify_rom(args.rompath, system)
    cartridge = None
    if case == 'pls1000-cart':
        if not args.cartridge:
            raise ValueError('pls1000-cart requires --cartridge; cartridge coverage cannot be omitted silently')
        data = args.cartridge.read_bytes()
        digest = hashlib.sha1(data).hexdigest()
        if len(data) != 0x40000 or digest not in CARTRIDGES:
            raise ValueError('cartridge must match a documented MAME pls1000_cart image')
        cartridge = {'title':CARTRIDGES[digest], 'sha1':digest}
    run = root/case
    run.mkdir()
    command = [str(args.mame), system, '-rompath', str(args.rompath), '-noreadconfig',
               '-skip_gameinfo', '-video', 'none', '-sound', 'none', '-nothrottle',
               '-autoboot_delay', '0', '-autoboot_script', str(HERE/'stock-replay.lua'),
               '-seconds_to_run', '65']
    if system == 'palmm100':
        command += ['-bios', '3.51e']
    if cartridge:
        command += ['-cart', str(args.cartridge)]
    environment = {**os.environ, 'SDL_VIDEODRIVER':'dummy', 'DRAGONBALL_CASE':case,
                   'DRAGONBALL_OUTPUT':str(run)}
    with (run/'mame.log').open('w') as log:
        result = subprocess.run(command, cwd=run, env=environment, stdout=log,
                                stderr=subprocess.STDOUT, timeout=120)
    contents = (run/'mame.log').read_text(errors='replace')
    if result.returncode or 'REPLAY_COMPLETE '+case not in contents or 'REPLAY_FAILED' in contents or '[LUA ERROR]' in contents:
        raise RuntimeError('incomplete replay: '+str(run/'mame.log')+'\n'+contents[-2000:])
    with (run/'trace.tsv').open() as stream:
        stages = list(csv.DictReader(stream, delimiter='\t'))
    expected_count = {'m100-boot-input':10, 'm100-wake':3, 'pls1000-boot':2, 'pls1000-cart':6}[case]
    if len(stages) != expected_count or len({s['stage'] for s in stages}) != expected_count:
        raise AssertionError('missing or duplicate checkpoints')
    failures = []
    for stage in stages:
        image_path = run/(stage['stage']+'.png')
        with Image.open(image_path) as image:
            image = image.convert('RGB')
            stage['size'] = list(image.size)
            stage['pixel_sha256'] = hashlib.sha256(image.tobytes()).hexdigest()
            stage['distinct_colors'] = len(image.getcolors(image.width*image.height) or [])
        stage['review_criterion'] = REVIEW[stage['stage']]
        stage['review_passed'] = None
        if stage['stage'] != 'early-startup' and stage['distinct_colors'] < 2:
            if stage['stage'] != 'display-off':
                failures.append(stage['stage']+': blank screen')
        if stage['stage'] == 'display-off' and stage['distinct_colors'] != 1:
            failures.append('display-off: display did not turn off')
    if case == 'pls1000-boot':
        last = stages[-1]
        if int(last['pc'],16) != 0x4064 or not int(last['lcd'],16)&0x80:
            failures.append('stock BIOS did not reach its enabled-LCD cartridge wait loop')
    if cartridge and int(stages[-1]['cart_reads']) == 0:
        failures.append('no cartridge reads observed')
    summary = {'case':case, 'rom':identity, 'cartridge':cartridge, 'command':command,
               'mame':str(args.mame), 'execution_complete':True, 'failures':failures,
               'screen_review_required':True, 'stages':stages}
    (run/'review.json').write_text(json.dumps(summary,indent=2)+'\n')
    sections = []
    for stage in stages:
        label = stage['stage']
        sections.append('<section><h2>'+html.escape(label)+'</h2><p>'+html.escape(stage['review_criterion'])+
                        '</p><img style="image-rendering:pixelated;max-width:100%" src="'+label+'.png">'+
                        '<pre>'+html.escape(json.dumps({k:v for k,v in stage.items() if k!='review_criterion'},indent=2))+'</pre></section>')
    (run/'review.html').write_text('<!doctype html><meta charset="utf-8"><title>DragonBall replay review</title>'+
                                  '<h1>'+html.escape(case)+'</h1><p>Review required. Completion is not UI acceptance.</p>'+''.join(sections))
    print(case+': '+('; '.join(failures) if failures else 'capture/hardware assertions complete; SCREEN REVIEW REQUIRED'),flush=True)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mame',type=Path,required=True)
    parser.add_argument('--rompath',type=Path,required=True)
    parser.add_argument('--case',choices=CASES,action='append',required=True)
    parser.add_argument('--cartridge',type=Path)
    parser.add_argument('--output',type=Path,help='retain a new disposable directory for manual screen review')
    args = parser.parse_args()
    args.mame = args.mame.resolve();args.rompath = args.rompath.resolve()
    if args.cartridge:
        args.cartridge = args.cartridge.resolve()
    with tempfile.TemporaryDirectory(prefix='dragonball-stock-') as temporary:
        output = args.output.resolve() if args.output else Path(temporary)
        if args.output:
            output.mkdir(exist_ok=False)
        results = [run_case(args,case,output) for case in dict.fromkeys(args.case)]
        (output/'summary.json').write_text(json.dumps(results,indent=2)+'\n')
        if not args.output:
            print('Diagnostics discarded; use --output for required screen review.')
        else:
            print('Review directory:', output)
        return 1 if any(result['failures'] for result in results) else 0


if __name__ == '__main__':
    raise SystemExit(main())
