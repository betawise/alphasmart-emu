# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Check the Neo SmallROM USB updater on MAME and optionally Moira."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time

HERE = Path(__file__).resolve().parent
HEADER = struct.Struct("<4s6BHI")


def exchange(link):
    stream = link.makefile("rb")
    sequence = address = 0

    def packet(op, ep=0, payload=b""):
        nonlocal sequence
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            sequence += 1
            size = 64 if op == 9 else len(payload)
            link.sendall(HEADER.pack(b"DUSB", 1, op, address, ep, 0, 0, size, sequence) + payload)
            reply = HEADER.unpack(stream.read(16))
            assert reply[:5] == (b"DUSB", 1, op | 128, address, ep)
            assert reply[-1] == sequence
            status, length = reply[6:8]
            if status == 1:
                continue
            assert status == 0, (op, ep, status)
            if op in (9, 16):
                assert length <= 64
                data = stream.read(length)
                assert len(data) == length
                return data
            return None
        raise TimeoutError((op, ep))

    def control(kind, request, value, index=0, length=0):
        packet(7, 0, struct.pack("<BBHHH", kind, request, value, index, length))
        data = packet(9)
        if kind & 128:
            packet(8)
        else:
            assert data == b""
        return data

    packet(1)
    deadline = time.monotonic() + 15
    while packet(16)[1] == 0:
        if time.monotonic() > deadline:
            raise TimeoutError("SmallROM SoftConnect")
    packet(3)
    device = control(128, 6, 0x100, length=18)
    assert device[:2] == b"\x12\x01" and device[7:12] == bytes.fromhex("401e0801bd")
    control(0, 5, 7)
    address = 7
    config = control(128, 6, 0x200, length=32)
    assert len(config) == 32 and config[20:24] == b"\x82\x02@\0" and config[27:31] == b"\x01\x02@\0"
    control(0, 9, 1)
    for ep in (1, 0x82):
        control(2, 1, 0, ep)

    def bulk(payload, expected):
        packet(8, 1, payload)
        assert packet(9, 2) == expected

    bulk(b"\x01", b"\x02\x30")
    packet(8, 1, b"?\xff\0reset")
    bulk(b"?Swtch\0\0", b"Switched")
    bulk(bytes.fromhex("1800000000000018"), bytes.fromhex("5600000000000056"))
    bulk(bytes.fromhex("1600000000000016"), bytes.fromhex("5400000000000054"))
    # Stage one full packet with a checksum. No erase or program command.
    data = bytes((i * 19 + 7) & 255 for i in range(64))
    request = struct.pack(">BIH", 2, len(data), sum(data))
    bulk(request + bytes([sum(request) & 255]), bytes.fromhex("4200000000000042"))
    bulk(data, bytes.fromhex("4300000000000043"))
    packet(2)
    assert packet(16)[:2] == bytes(2)
    stream.close()


NEO1_SIZE = 0x200000
NEO2_SIZE = 0x400000


def command(binary, machine, roms):
    return [str(binary), machine, "-noreadconfig", "-rompath", str(roms),
            "-video", "none", "-sound", "none", "-nothrottle", "-skip_gameinfo"]


def saved_flash(folder, machine, image):
    flash = folder / "nvram" / machine / "flashnv"
    flash.parent.mkdir(parents=True)
    flash.write_bytes(image)
    return flash


def check_controller(binary, folder, machine, roms, image):
    flash = saved_flash(folder, machine, image)
    script = Path(__file__).with_name("neo-controller.lua").resolve()
    cmd = command(binary, machine, roms) + [
        "-autoboot_delay", "0", "-autoboot_script", str(script), "-seconds_to_run", "3"]
    subprocess.run(cmd, cwd=folder, env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                   timeout=15, check=True)
    assert (folder / "controller-ok").is_file(), machine
    assert flash.read_bytes() == image, machine


def run(binary, folder, small, firmware, mixed, moira, mame_plugins):
    machine = "asmaneo"
    image = bytearray(small.ljust(NEO1_SIZE, b"\xff"))
    roms = folder / "roms"
    early = roms / machine
    early.mkdir(parents=True)
    (early / "smallos3kneorom-2005.os3kos").write_bytes(small)
    system = (firmware / "os3kneorom.os3kos").read_bytes()
    (early / "os3kneorom.os3kos").write_bytes(system)
    if mixed:
        assert hashlib.sha256(system).hexdigest() == "32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0"
        image[0x10000:0x70000] = system[:0x60000]
        image[0x6000:0x6400] = system[0x60000:0x60400]
        image[0x1ffc00:] = system[0x60400:]
        # Leave NVRAM absent to exercise each backend's firmware assembler.
        if moira:
            (early / "smallos3kneorom.os3kos").write_bytes(small)
        flash = folder / "nvram" / machine / "flashnv"
    else:
        late = (firmware / "smallos3kneorom.os3kos").read_bytes()
        later = roms / "asmaneo2"
        later.mkdir()
        (later / "smallos3kneorom.os3kos").write_bytes(late)
        (later / "os3kneorom.os3kos").write_bytes(system)
        check_controller(binary, folder / "neo-controller", machine, roms,
                         late.ljust(NEO1_SIZE, b"\xff"))
        check_controller(binary, folder / "neo2-controller", "asmaneo2", roms,
                         small.ljust(NEO2_SIZE, b"\xff"))
        flash = saved_flash(folder, machine, image)
    plugin = folder / "plugins/isp1161"
    plugin.mkdir(parents=True)
    (plugin / "init.lua").write_bytes(Path(__file__).with_suffix(".lua").read_bytes())
    (plugin / "plugin.json").write_text(json.dumps({"plugin": dict(
        name="isp1161", description="Neo USB test", version="1", author="BetaWise",
        type="plugin", start="false")}))
    with socket.socket() as server:
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(10)
        (folder / "link.usb").write_text(f"socket.127.0.0.1:{server.getsockname()[1]}")
        plugin_path = str(plugin.parent)
        if not moira:
            plugin_path += f";{mame_plugins}"
        cmd = command(binary, machine, roms) + [
            "-plugins", "-plugin", "isp1161", "-pluginspath", plugin_path,
            "-usbc", "link.usb", "-seconds_to_run", "30"]
        done = folder / "done"
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", ISP1161_DONE=str(done))
        with subprocess.Popen(cmd, cwd=folder, env=env) as proc:
            try:
                with server.accept()[0] as link:
                    link.settimeout(5)
                    exchange(link)
                    done.touch()
                assert proc.wait(timeout=15) == 0
            finally:
                if proc.poll() is None:
                    proc.kill()
    assert flash.read_bytes() == image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("smallrom", type=Path, help="private 2005 SmallROM")
    parser.add_argument("firmware", type=Path, help="directory with Neo2 SmallROM and System 3.15")
    parser.add_argument("--mame", type=Path, required=True)
    parser.add_argument("--mame-plugins", type=Path, help="MAME's stock plugins directory")
    parser.add_argument("--moira", type=Path, help="BetaWise MAME-compatible Moira runner")
    parser.add_argument("--scratch", type=Path, required=True, help="disk-backed scratch parent")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without -O; these checks use assertions")
    small = args.smallrom.read_bytes()
    assert hashlib.sha256(small).hexdigest() == "485dac693df00c8149da688bb69c9b51494dacdb512e4cfd9dd9e932498bb81d"
    mame_plugins = (args.mame_plugins or args.mame.resolve().parent / "plugins").resolve()
    if not (mame_plugins / "boot.lua").is_file():
        parser.error("Supply MAME's stock plugins directory with --mame-plugins")
    for name, runner in (("MAME", args.mame), ("Moira", args.moira)):
        if runner is None:
            continue
        for mixed in (False, True):
            with tempfile.TemporaryDirectory(prefix="isp1161-", dir=args.scratch.resolve()) as directory:
                run(runner.resolve(), Path(directory), small, args.firmware.resolve(), mixed,
                    name == "Moira", mame_plugins)
            image = "SmallROM + System 3.15" if mixed else "SmallROM only"
            print(f"PASS {name}: {image}, updater enumeration, staging and unchanged flash", flush=True)


if __name__ == "__main__":
    main()
