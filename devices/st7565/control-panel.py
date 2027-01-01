#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Run the original private Control Panel LCD RAM diagnostic against MAME."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import tempfile

CONTROL_PANEL_SHA256 = "503e2aaa9ebdb85b7a693d0c75f8e1687da6cef16411cc27d66915cbae28c3f6"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.set_defaults(mame=Path(__file__).resolve().parents[3] / "mame/mame")
    parser.add_argument("--rompath", required=True)
    parser.add_argument("--control-panel", required=True, type=Path)
    parser.add_argument("--output", type=Path, help="new directory for private logs and disposable state")
    args = parser.parse_args()
    applet = args.control_panel.resolve()
    if digest(applet) != CONTROL_PANEL_SHA256:
        parser.error("unsupported Control Panel image: expected NEO Manager 3.9.3 Control Panel 1.7 SHA-256 " + CONTROL_PANEL_SHA256)
    executable = args.mame.resolve()
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="control-panel-lcd-"))
    if args.output:
        output.mkdir(parents=True, exist_ok=False)
    rompath = os.pathsep.join(str(Path(p).resolve()) for p in args.rompath.split(os.pathsep))
    command = [str(executable), "asmaneo2", "-rompath", rompath, "-video", "none",
               "-sound", "none", "-nothrottle", "-seconds_to_run", "15",
               "-inipath", str(output), "-cfg_directory", str(output / "cfg"),
               "-nvram_directory", str(output / "nvram"), "-state_directory", str(output / "state"),
               "-snapshot_directory", str(output / "snap"),
               "-autoboot_script", str(Path(__file__).with_suffix(".lua").resolve()), '-noreadconfig']
    manifest = {"command": command, "control_panel": {"path": str(applet), "sha256": digest(applet)},
                "mame": {"path": str(executable), "sha256": digest(executable)}}
    # Record candidate ROM containers as well as the emulator's own audit output.
    manifest["rom_inputs"] = [
        {"path": str(p), "sha256": digest(p)}
        for directory in rompath.split(os.pathsep)
        for name in ["asmaneo2.zip", "asmaneo2.7z", "asmaneo2/os3kneorom.os3kos",
                     "asmaneo2/smallos3kneorom.os3kos"]
        if (p := Path(directory) / name).is_file()
    ]
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Artifacts: {output}", flush=True)
    timed_out = False
    try:
        result = subprocess.run(command, capture_output=True, timeout=60,
                                env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy",
                                     "CP_DIAG_IMAGE": str(applet), "CP_DIAG_OUTPUT": str(output)}, cwd=output.resolve())
        stdout, stderr, status = result.stdout, result.stderr, result.returncode
    except subprocess.TimeoutExpired as exc:
        stdout, stderr, status = exc.stdout or b"", exc.stderr or b"", None
        timed_out = True
    (output / "stdout.log").write_bytes(stdout)
    (output / "stderr.log").write_bytes(stderr)
    text = stdout.decode(errors="replace")
    errors = (stdout + stderr).lower()
    passed = (status == 0 and not timed_out and "PASS Control Panel LCD RAM:" in text
              and not re.search(r"^FAIL\b", text, re.MULTILINE)
              and not any(s in errors for s in [b"lua error", b"error in callback", b"runtime error"]))
    artifacts = {str(p.relative_to(output)): digest(p) for p in output.rglob("*")
                 if p.is_file() and p.suffix in {".ram", ".tsv", ".log"}}
    (output / "result.json").write_text(json.dumps({"passed": passed, "exit": status,
                                                        "timeout": timed_out, "sha256": artifacts}, indent=2) + "\n")
    print(text, end="")
    if not passed:
        print(stderr.decode(errors="replace"))
        print("FAIL: missing success, emulator error, or timeout")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
