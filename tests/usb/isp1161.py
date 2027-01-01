# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Run with python3 tests/usb/isp1161.py PATH_TO_2005_SMALLROM ROMPATH.

Pass --mixed to exercise the 2 MiB asmaneo with System 3.15 installed.
ROMPATH must contain the unpacked asmaneo2 set. The default run also checks
both boards with swapped SmallROMs. Neither updater test enters the main OS.
"""
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(os.environ["MAME_SOURCE_ROOT"]).resolve()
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


def command(machine, roms):
    return [str(ROOT / "mame"), machine, "-noreadconfig", "-rompath", str(roms),
            "-video", "none", "-sound", "none", "-nothrottle", "-skip_gameinfo"]


def saved_flash(folder, machine, image):
    flash = folder / "nvram" / machine / "flashnv"
    flash.parent.mkdir(parents=True)
    flash.write_bytes(image)
    return flash


def check_controller(folder, machine, roms, image):
    flash = saved_flash(folder, machine, image)
    script = Path(__file__).with_name("neo-controller.lua").resolve()
    cmd = command(machine, roms) + [
        "-autoboot_delay", "0", "-autoboot_script", str(script), "-seconds_to_run", "3"]
    subprocess.run(cmd, cwd=folder, env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                   timeout=15, check=True)
    assert (folder / "controller-ok").is_file(), machine
    assert flash.read_bytes() == image, machine


def run(folder, small, roms, mixed):
    machine = "asmaneo"
    image = bytearray(small.ljust(NEO1_SIZE, b"\xff"))
    early = folder / "roms/asmaneo"
    early.mkdir(parents=True)
    (early / "smallos3kneorom-2005.os3kos").write_bytes(small)
    system = (roms / "asmaneo2/os3kneorom.os3kos").read_bytes()
    (early / "os3kneorom.os3kos").write_bytes(system)
    if mixed:
        assert hashlib.sha256(system).hexdigest() == "32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0"
        image[0x10000:0x70000] = system[:0x60000]
        image[0x6000:0x6400] = system[0x60000:0x60400]
        image[0x1ffc00:] = system[0x60400:]
        # Leave NVRAM absent to exercise the default asmaneo seed.
        flash = folder / "nvram" / machine / "flashnv"
    else:
        late = (roms / "asmaneo2/smallos3kneorom.os3kos").read_bytes()
        check_controller(folder / "neo1", "asmaneo", folder / "roms",
                         late.ljust(NEO1_SIZE, b"\xff"))
        check_controller(folder / "neo2", "asmaneo2", roms, small.ljust(NEO2_SIZE, b"\xff"))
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
        cmd = command(machine, folder / "roms") + [
            "-plugins", "-plugin", "isp1161", "-pluginspath", f"plugins;{ROOT / 'plugins'}",
            "-usbc", "link.usb", "-seconds_to_run", "600"]
        with subprocess.Popen(cmd, cwd=folder, env=dict(os.environ, SDL_VIDEODRIVER="dummy")) as proc:
            try:
                with server.accept()[0] as link:
                    link.settimeout(5)
                    exchange(link)
                    (folder / "done").touch()
                    assert proc.wait(timeout=10) == 0
            finally:
                if proc.poll() is None:
                    proc.kill()
    assert flash.read_bytes() == image


if __name__ == "__main__":
    small = Path(sys.argv[1]).read_bytes()
    assert hashlib.sha256(small).hexdigest() == "485dac693df00c8149da688bb69c9b51494dacdb512e4cfd9dd9e932498bb81d"
    with tempfile.TemporaryDirectory() as directory:
        run(Path(directory), small, Path(sys.argv[2]).resolve(), "--mixed" in sys.argv)
    print("PASS ISP1161 Neo SmallROM enumeration, version, buffer upload and unchanged flash")
