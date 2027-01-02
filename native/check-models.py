#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Qualify three hardware profiles with disposable private-ROM sessions."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("acceptance", type=Path)
    parser.add_argument("neo_firmware", type=Path, help="System 3.15, newer SmallROM, AlphaWord and Calculator")
    parser.add_argument("early_smallrom", type=Path, help="original 2005 SmallROM package")
    parser.add_argument("classic_firmware", type=Path, help="3000 System 3.01 and applets")
    parser.add_argument("--wasm", type=Path)
    parser.add_argument("--startup-applet", type=Path)
    parser.add_argument("--usb", action="store_true", help="also run neotools document and Calculator round trips")
    parser.add_argument("--printer", action="store_true", help="also qualify direct USB printing on Neo and Neo2")
    parser.add_argument("--flash-boundary", action="store_true", help="upload Calculator into each model's last contiguous slot")
    args = parser.parse_args()
    scratch = HERE / "build"
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="models-", dir=scratch) as temporary:
        root = Path(temporary)
        folders = {}
        for model in ("Neo", "Neo2"):
            folder = folders[model] = root / model
            folder.mkdir()
            for name in ("os3kneorom.os3kos", "alphawordplus.os3kapp", "calculator.os3kapp"):
                shutil.copyfile(args.neo_firmware / name, folder / name)
            small = args.early_smallrom if model == "Neo" else args.neo_firmware / "smallos3kneorom.os3kos"
            shutil.copyfile(small, folder / "smallos3kneorom.os3kos")
        folders["3000"] = args.classic_firmware.resolve()

        for model, folder in folders.items():
            command = [args.acceptance.resolve(), model, folder]
            printer = args.printer and model != "3000"
            subprocess.run(command, cwd=root, check=True, timeout=120)
            if args.flash_boundary:
                subprocess.run([*command, "--flash-boundary"], cwd=root, check=True, timeout=120)
            if printer:
                subprocess.run([*command, "--printer"], cwd=root, check=True, timeout=120)
            if args.wasm:
                command = ["node", HERE / "check-web.cjs", args.wasm.resolve(), model, folder]
                if printer:
                    command.append("--printer")
                subprocess.run(command, cwd=root, check=True, timeout=120)
                if args.startup_applet:
                    subprocess.run([*command, args.startup_applet.resolve()],
                                   cwd=root, check=True, timeout=120)
            if args.usb:
                command = [sys.executable, "-B", HERE / "check-usb.py",
                           args.acceptance.resolve(), model, folder]
                subprocess.run(command, cwd=root, check=True, timeout=180)
                subprocess.run([*command, "--calculator"], cwd=root, check=True, timeout=180)

        # Firmware, not hardware selection, owns the native applet ceiling.
        # The mixed cases qualify offline boot only: an incompatible USB
        # driver in SmallROM/System must not change the selected USB chip.
        for model, source in (("Neo", args.neo_firmware / "smallos3kneorom.os3kos"),
                              ("Neo2", args.early_smallrom)):
            folder = folders[model]
            shutil.copyfile(source, folder / "smallos3kneorom.os3kos")
            # The historical filename must not imply a particular revision
            # or hardware profile. Content drives the applet ceiling.
            (folder / "smallos3kneorom.os3kos").rename(folder / "smallos3kneorom-2005.os3kos")
            result = subprocess.run([args.acceptance.resolve(), model, folder, "--boot-frames"],
                                    cwd=root, check=True, timeout=120, stdout=subprocess.PIPE)
            if len(result.stdout) != 6 * 264 * 65:
                raise RuntimeError("Incomplete mixed-SmallROM boot capture")
            if args.wasm:
                subprocess.run(["node", HERE / "check-web.cjs", args.wasm.resolve(), model, folder],
                               cwd=root, check=True, timeout=120)
            print(f"PASS {model} alternate SmallROM boot, glyphs, ceiling and session", flush=True)


if __name__ == "__main__":
    main()
