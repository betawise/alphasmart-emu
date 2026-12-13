#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Check EZ328 chip-select register writes using an AS3000 MAME build."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mame", type=Path)
    parser.add_argument("rompath", type=Path)
    args = parser.parse_args()
    script = Path(__file__).with_name("chip-select.lua").resolve()
    command = [
        str(args.mame.resolve()), "asma3k", "-noreadconfig",
        "-rompath", str(args.rompath.resolve()), "-video", "none",
        "-sound", "none", "-nothrottle", "-seconds_to_run", "5",
        "-autoboot_delay", "0", "-autoboot_script", str(script),
    ]
    with tempfile.TemporaryDirectory(prefix="ez328-chip-select-") as directory:
        result = subprocess.run(
            command, cwd=directory,
            env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy"},
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30,
        )
    print(result.stdout, end="")
    return 0 if result.returncode == 0 and (
        "PASS EZ328 chip-select writes" in result.stdout.splitlines()
    ) else 1


if __name__ == "__main__":
    raise SystemExit(main())
