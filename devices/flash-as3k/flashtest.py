#!/usr/bin/env python3
# license:BSD-3-Clause
"""AS3000 flash checks: device commands, and SmartApplet persistence.

Runs a MAME build of the asma3k driver with disposable NVRAM/configuration.
Needs the user's own AS3000 ROMs (asma3k set) and a SmartApplet image to mount
(Betawise's HelloWorld by default expectations: ID A1A0, "hello, world").
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_mame(args, work, script, extra, seconds):
    log = work / "mame.log"
    command = [str(args.mame), "asma3k", "-rompath", str(args.rompath),
               "-nvram_directory", str(work / "nvram"), "-cfg_directory", str(work / "cfg"),
               "-snapshot_directory", str(work / "snap"), "-video", "none", "-sound", "none",
               "-nothrottle", "-seconds_to_run", str(seconds), "-autoboot_delay", "0",
               "-autoboot_script", str(script), *extra]
    env = {**os.environ, "SDL_VIDEODRIVER": "dummy"}
    with log.open("w") as out:
        subprocess.run(command, cwd=work, env=env, stdout=out, stderr=subprocess.STDOUT,
                       timeout=seconds + 120)
    text = log.read_text(errors="replace")
    (work / "command.txt").write_text(" ".join(command) + "\n")
    return text


def report(name, text, marker):
    for line in text.splitlines():
        if line.startswith(("CHECK ", "SUMMARY ", "PARK ", "APPLETS ", "LCD ", "PASS ", "FAIL ", "LUA ERROR")):
            print(f"  {line}")
    ok = f"PASS {marker}" in text.splitlines() and "LUA ERROR" not in text
    print(f"{'PASS' if ok else 'FAIL'} {name}")
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mame", type=Path, required=True, help="MAME executable with the asma3k driver")
    parser.add_argument("--rompath", type=Path, required=True, help="directory containing asma3k/ ROMs")
    parser.add_argument("--applet", type=Path, required=True,
                        help="SmartApplet image mounted in every case (the firmware must reach its idle loop)")
    parser.add_argument("--applet-id", default="A1A0", help="applet ID expected in flash (hex)")
    parser.add_argument("--text", default="hello, world", help="LCD text expected after launch")
    parser.add_argument("--output", type=Path, help="keep logs here (default: new temporary directory)")
    args = parser.parse_args()
    args.mame, args.rompath, args.applet = args.mame.resolve(), args.rompath.resolve(), args.applet.resolve()
    output = (args.output or Path(tempfile.mkdtemp(prefix="as3k-flash-"))).resolve()
    output.mkdir(parents=True, exist_ok=True)
    print(f"Output: {output}")
    for rom in sorted((args.rompath / "asma3k").glob("*.os3kos")):
        print(f"ROM {rom.name} sha256={sha256(rom)}")
    print(f"APPLET {args.applet.name} sha256={sha256(args.applet)}")

    results = []
    work = output / "device"
    work.mkdir()
    text = run_mame(args, work, HERE / "device.lua", ["-applet", str(args.applet)], 90)
    results.append(report("flash-device", text, "flash-device"))

    def persist_script(case):
        script = output / f"{case}.lua"
        script.write_text(f'local test_case = "{case}"\nlocal applet_id = "{args.applet_id.upper()}@"\n'
                          f'local expected_text = "{args.text}"\n' + (HERE / "persist.lua").read_text())
        return script

    first = output / "persist-slot"
    first.mkdir()
    text = run_mame(args, first, persist_script("persist-slot"), ["-applet", str(args.applet)], 30)
    results.append(report("persist-slot", text, "persist-slot"))

    flash = first / "nvram" / "asma3k" / "flash"
    second = output / "persist-restart"
    (second / "nvram" / "asma3k").mkdir(parents=True)
    if flash.is_file():
        shutil.copy2(flash, second / "nvram" / "asma3k" / "flash")  # flash only: SRAM starts fresh
        text = run_mame(args, second, persist_script("persist-restart"), [], 30)
        results.append(report("persist-restart", text, "persist-restart"))
    else:
        found = sorted(p.name for p in (first / "nvram" / "asma3k").glob("*")) if (first / "nvram" / "asma3k").is_dir() else []
        print(f"  missing flash NVRAM after the first run; found {found}")
        results.append(report("persist-restart", "", "persist-restart"))

    print(f"{sum(results)}/{len(results)} AS3000 flash checks passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
