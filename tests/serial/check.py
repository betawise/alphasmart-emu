# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare Neo UART loopback on MAME and the Moira Lua runner."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "native"))
from benchmark import prepare


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mame", type=Path)
    parser.add_argument("moira", type=Path)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("early_smallrom", type=Path)
    parser.add_argument("--scratch", type=Path, required=True)
    parser.add_argument("--acceptance", type=Path, help="also run a stock System 3.15 IrLAP discovery exchange")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="serial-", dir=args.scratch.resolve()) as directory:
        root = Path(directory)
        for driver in ("asmaneo", "asmaneo2"):
            for backend, runner in (("MAME", args.mame), ("Moira", args.moira)):
                work = root / backend / driver
                roms = work / "roms" / driver
                roms.mkdir(parents=True)
                shutil.copyfile(args.firmware / "os3kneorom.os3kos", roms / "os3kneorom.os3kos")
                small = args.early_smallrom if driver == "asmaneo" else args.firmware / "smallos3kneorom.os3kos"
                shutil.copyfile(small, roms / "smallos3kneorom.os3kos")
                if driver == "asmaneo":
                    shutil.copyfile(small, roms / "smallos3kneorom-2005.os3kos")
                command = [runner.resolve(), driver, "-noreadconfig", "-rompath", work / "roms",
                           "-nonvram_save", "-video", "none", "-sound", "none", "-nothrottle",
                           "-autoboot_delay", "0", "-autoboot_script", HERE / "loopback.lua",
                           "-seconds_to_run", "3"]
                result = subprocess.run(command, cwd=work, timeout=20, check=True, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        env=dict(os.environ, SDL_VIDEODRIVER="dummy"))
                if "PASS UART1 NRZ and UART2 SIR loopback" not in result.stdout:
                    raise RuntimeError(f"{backend} {driver}\n{result.stdout}")
                print(f"PASS {backend} {driver}: NRZ, SIR and receive interrupts", flush=True)
        if args.acceptance:
            for model in ("Neo", "Neo2"):
                work = root / model
                work.mkdir()
                firmware = work / "firmware"
                firmware.mkdir()
                for name in ("os3kneorom.os3kos", "alphawordplus.os3kapp", "calculator.os3kapp"):
                    shutil.copyfile(args.firmware / name, firmware / name)
                small = args.early_smallrom if model == "Neo" else args.firmware / "smallos3kneorom.os3kos"
                shutil.copyfile(small, firmware / "smallos3kneorom.os3kos")
                subprocess.run([args.acceptance.resolve(), model, firmware, "--mame-fixture"],
                               cwd=work, check=True, timeout=60)
                driver = prepare(work, model, firmware, work / "fixture/editor")
                command = [args.moira.resolve(), driver, "-noreadconfig", "-rompath", work / "roms",
                           "-nonvram_save", "-autoboot_delay", "0",
                           "-autoboot_script", HERE / "discovery.lua", "-seconds_to_run", "15"]
                result = subprocess.run(command, cwd=work, timeout=60, check=True, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if "PASS stock IrDA discovery" not in result.stdout:
                    raise RuntimeError(f"Moira {model}\n{result.stdout}")
                print(f"PASS Moira {model}: stock IrDA discovery", flush=True)


if __name__ == "__main__":
    main()
