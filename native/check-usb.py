#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Round-trip an AlphaWord document with neotools on a disposable guest."""
import argparse
import asyncio
import struct
import sys
from pathlib import Path
from model_ids import MODELS, model_id

WORKSPACE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(WORKSPACE / 'neotools'))
from usbip_bridge import Classic, DesktopExport, Neo
from neotools import file, text_file
from neotools.applet.manager import install_applet
from neotools.applet.constants import AppletIds
from neotools.device import Device


def wait_for_packet(loop, transfer, timeout=5000):
    """Run an async USB operation for a synchronous neotools caller."""
    future = asyncio.run_coroutine_threadsafe(transfer, loop)
    try:
        return future.result(timeout / 1000)
    except TimeoutError:
        future.cancel()
        raise


class Endpoint:
    def __init__(self, port, descriptor):
        self.port = port
        self.bEndpointAddress = descriptor[2]
        self.bmAttributes = descriptor[3]
        self.number = self.bEndpointAddress & 15

    def read(self, size, timeout):
        packet = self.port.export.bulk(1, self.number, b'', size)
        return wait_for_packet(self.port.loop, packet, timeout)

    def write(self, data, timeout):
        packet = self.port.export.bulk(0, self.number, bytes(data), len(data))
        wait_for_packet(self.port.loop, packet, timeout)
        return len(data)


class Port:
    """PyUSB operations used by Device, bound only to the test guest."""
    def __init__(self, export, proc):
        self.export = export
        self.chip = export.chip
        self.proc = proc
        self.loop = asyncio.get_running_loop()
        self.idProduct = int.from_bytes(export.device[10:12], 'little')
        self.config = export.config

    def __getitem__(self, index):
        if index != 0:
            raise IndexError(index)
        return {(0, 0): self}

    def endpoints(self):
        pos = 0
        endpoints = []
        while pos < len(self.config):
            size = self.config[pos]
            if size < 2 or pos + size > len(self.config):
                raise ValueError("invalid configuration")
            descriptor = self.config[pos:pos+size]
            if descriptor[1] == 5 and size >= 7:
                endpoints.append(Endpoint(self, descriptor))
            pos += size
        return endpoints

    def set_configuration(self):
        setup = struct.pack('<BBHHH', 0, 9, self.config[5], 0, 0)
        wait_for_packet(self.loop, self.chip.control(setup))
        # Both firmwares enumerate before the keyboard handoff is complete.
        if self.idProduct == 0xbd04:
            line = wait_for_packet(self.loop, self.proc.stdout.readline(), 15000)
            if line != b'Keyboard mode\n':
                raise RuntimeError("Firmware did not finish switching to keyboard mode")

    def ctrl_transfer(self, bmRequestType, bRequest, wValue, wIndex, data_or_wLength):
        payload = bytes(data_or_wLength)
        setup = struct.pack('<BBHHH', bmRequestType, bRequest, wValue, wIndex, len(payload))
        wait_for_packet(self.loop, self.chip.control(setup, payload))
        return len(payload)


def documents(device, reopened):
    word = AppletIds.ALPHAWORD
    mapping = text_file.character_map_name_to_filepath('default')
    charset = text_file.read_character_map_file(mapping)

    def read_document():
        attrs = file.get_file_attributes(device, word, 1)
        if attrs is None or attrs.space != 1:
            raise ValueError('File 1 missing')
        raw = file.read_file(device, word, attrs)
        return text_file.export_text_from_neo(raw, charset)

    # Cross the 1024-byte Manager block boundary and end with a short packet.
    text = 'Transfer test\n' + ''.join(
        f'Line {i:02d}\tThe quick brown fox jumps over the lazy dog.\n' for i in range(24))
    if not reopened:
        if read_document() != 'ab':
            raise ValueError('neotools did not read the two letters typed by the guest')
        data = text_file.import_text_to_neo(text, charset)
        device.dialogue_start()
        file.raw_write_file(device, data, word, 1, True)
        device.dialogue_end()
        print('neotools read the typed document and wrote', len(data), 'bytes')
    if read_document() != text:
        raise ValueError('File 1 did not match the transferred document')
    print('Exact neotools readback:', len(text), 'characters',
          'after restart' if reopened else 'before restart')


async def manager(chip, proc, reopened, package):
    status, _ = await chip.request(1)
    if status:
        raise RuntimeError('USB cable attach failed')
    export = DesktopExport(chip)
    await export.discover()
    if export.device[8:12] != bytes.fromhex('1e0804bd'):
        raise ValueError('unexpected HID identity')
    keyboard = Device(Port(export, proc))
    await asyncio.to_thread(keyboard.flip_to_comms_mode)
    while (await chip.state())[1]:
        await asyncio.sleep(.005)
    await export.discover()
    if export.device[8:12] != bytes.fromhex('1e0801bd'):
        raise ValueError('communications mode did not enumerate')
    port = Port(export, proc)
    device = Device(port)
    device.init()
    await asyncio.to_thread(port.set_configuration)
    # Match the host re-enumeration interval used by MAME's USB/IP probe.
    await asyncio.sleep(.1)
    await asyncio.to_thread(device.write, [1])
    response = await asyncio.to_thread(device.read, 8)
    expected = b'\x02\x30' if isinstance(chip, Neo) else b'\x02\x20'
    if response != expected:
        raise ValueError('unexpected Manager protocol version ' + response.hex())
    print('081e:bd04 -> 081e:bd01, Manager protocol 0x' + response.hex())
    if package is None:
        await asyncio.to_thread(documents, device, reopened)
    else:
        await asyncio.to_thread(install_applet, device, package)
    status, _ = await chip.request(6)
    if status:
        raise RuntimeError('USB cable detach failed')


async def test(binary, model, folder, port, calculator):
    if not __debug__:
        raise RuntimeError('neotools checksum assertions require Python without -O')
    package = (Path(folder) / 'calculator.os3kapp').read_bytes() if calculator else None
    mode = '--install-calculator' if calculator else '--reopen'
    peers = asyncio.Queue()
    server = None
    if model_id(model) != '3000':
        server = await asyncio.start_server(lambda r, w: peers.put_nowait((r, w)), '127.0.0.1', 0)
        if not server.sockets:
            raise RuntimeError("loopback sockets unavailable")
        port = server.sockets[0].getsockname()[1]
    proc = await asyncio.create_subprocess_exec(binary, model, folder, str(port), mode,
                                                stdout=asyncio.subprocess.PIPE)
    try:
        for reopened in ((False,) if calculator else (False, True)):
            async with asyncio.timeout(90):
                while (line := await proc.stdout.readline()) != b'Ready\n':
                    if not line:
                        raise RuntimeError('guest failed to start')
                    print(line.decode().strip())
                if server:
                    chip = Neo(*await peers.get())
                else:
                    chip = Classic(*await asyncio.open_connection('127.0.0.1', port))
                try:
                    await manager(chip, proc, reopened, package)
                finally:
                    chip.writer.close()
                    await chip.writer.wait_closed()
        output, _ = await asyncio.wait_for(proc.communicate(), 30)
        print(output.decode().strip())
        if proc.returncode:
            raise RuntimeError('guest failed to disconnect')
    finally:
        if server:
            server.close()
            await server.wait_closed()
        if proc.returncode is None:
            proc.kill()
            await proc.wait()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary')
    parser.add_argument('model', type=model_id, choices=MODELS)
    parser.add_argument('folder')
    parser.add_argument('--calculator', action='store_true', help='install and run Calculator')
    parser.add_argument('--port', type=int, default=13240)
    asyncio.run(test(**vars(parser.parse_args())))
