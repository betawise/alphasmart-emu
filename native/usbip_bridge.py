#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Export a running AlphaSmart desktop emulator to Linux USB/IP."""
import argparse
import asyncio
import contextlib
import errno
import logging
import struct

import usbip_protocol as usbip


class Neo(usbip.Chip):
    address = 0

    async def request(self, op, ep=0, data=b''):
        # Monitor, URBs and unlink all share one ordered DUSB stream.
        async with self.lock:
            pending = asyncio.create_task(self.exchange(op, ep, data))
            try:
                return await asyncio.shield(pending)
            except asyncio.CancelledError:
                await pending
                raise

    async def exchange(self, op, ep, data):
        if op == 2:
            self.address = 0
        code = {0: 16, 1: 1, 2: 3, 3: 7, 4: 8, 5: 9, 6: 2}[op]
        self.sequence += 1
        length = 64 if op == 5 else len(data)
        header = struct.pack('<5s5BHI', b'DUSB\1', code, self.address, ep, 0, 0,
                             length, self.sequence)
        self.writer.write(header + data)
        await self.writer.drain()
        reply = await self.reader.readexactly(16)
        status, length, sequence = struct.unpack_from('<BHI', reply, 9)
        if reply[:5] != header[:5] or reply[5] != (code | 128) or sequence != self.sequence:
            raise ValueError('DUSB reply mismatch')
        payload = await self.reader.readexactly(length) if not status and op in (0, 5) else b''
        return status, payload

    async def state(self):
        status, data = await self.request(0)
        if status or len(data) != 8:
            raise ValueError('invalid DUSB status')
        return data

    async def ready(self, timeout=15, enabled=True):
        async with asyncio.timeout(timeout):
            while not (await self.state())[1]:
                await asyncio.sleep(.01)

    async def control(self, setup, data=b''):
        async with self.control_lock:
            await self.packet(3, 0, setup)
            if setup[0] & 128:
                length = int.from_bytes(setup[6:8], 'little')
                result = bytearray()
                while len(result) < length:
                    part = await self.packet(5)
                    result.extend(part)
                    if len(part) < 64:
                        break
                await self.packet(4)
                return bytes(result[:length])
            for offset in range(0, len(data), 64):
                await self.packet(4, 0, data[offset:offset+64])
            await self.packet(5)
            if setup[:2] == b'\0\5':
                self.address = setup[2]
            return b''


class Classic(usbip.Chip):
    async def control(self, setup, data=b''):
        # Allow the firmware I²C handler to clear the previous EP0 status
        # before a new SETUP replaces it. Never retry a mutating request.
        for attempt in range(3):
            await asyncio.sleep(.003)
            reply = await super().control(setup, data)
            if setup[:2] != b'\x80\x06' or setup[3] not in (1, 2):
                return reply
            length = int.from_bytes(setup[6:8], 'little')
            expected = 18 if setup[3] == 1 else 9
            if setup[3] == 2 and len(reply) >= 9:
                expected = int.from_bytes(reply[2:4], 'little')
            if len(reply) == min(length, expected) and reply[1:2] == setup[3:4]:
                return reply
            logging.warning('Short D11 descriptor, attempt %d', attempt + 1)
        raise usbip.USBError(-errno.EPROTO)


class DesktopExport(usbip.Export):
    async def _discover(self):
        await super()._discover()
        self.pending = {}
        self.sizes = {}
        offset = 0
        while offset < len(self.config):
            length, kind = self.config[offset:offset+2]
            if length < 2 or offset + length > len(self.config):
                raise ValueError('Invalid descriptor length')
            if kind == 5 and length >= 7:
                address, _, size = struct.unpack_from('<BBH', self.config, offset+2)
                if not 1 <= size <= 64:
                    raise ValueError('Invalid full-speed packet size')
                self.sizes[address] = size
            offset += length

    async def bulk(self, direction, ep, data, length, flags=0):
        address = ep | (direction << 7)
        size = self.sizes.get(address)
        if not size:
            raise usbip.USBError(-errno.EPIPE)
        async with self.endpoint_locks.setdefault(address, asyncio.Lock()):
            if direction:
                # A single Neo packet can satisfy several eight-byte libusb reads.
                pending = self.pending.setdefault(address, bytearray())
                while len(pending) < length:
                    block = await self.chip.packet(5, ep)
                    pending.extend(block)
                    if len(block) < size:
                        break
                result = bytes(pending[:length])
                del pending[:length]
                return result
            for offset in range(0, length, size):
                await self.chip.packet(4, ep, data[offset:offset+size])
            if not length or (flags & 0x40 and length % size == 0):
                await self.chip.packet(4, ep)
            return b''


async def run(model, socket, port):
    from model_ids import model_id
    host = '127.0.0.1'
    if model_id(model) != '3000':
        peer = asyncio.get_running_loop().create_future()

        def accept(reader, writer):
            if peer.done():
                writer.close()
            else:
                peer.set_result(Neo(reader, writer))

        async with await asyncio.start_server(accept, host, socket):
            logging.info('Waiting for Neo on %s:%d', host, socket)
            chip = await peer
    else:
        chip = Classic(*await asyncio.open_connection(host, socket))
    export = DesktopExport(chip)
    lock = asyncio.Lock()
    connected = False

    async def client(reader, writer):
        nonlocal connected
        try:
            async with lock:
                if not connected:
                    status, _ = await chip.request(1)
                    if status:
                        raise ConnectionError('USB attach failed')
                    connected = True
                if not export.active:
                    await export.discover()
            await export.client(reader, writer)
        except (ConnectionError, TimeoutError, usbip.USBError, ValueError):
            logging.exception('USB/IP enumeration failed')
        finally:
            writer.close()

    try:
        async with await asyncio.start_server(client, host, port) as server:
            logging.info('USB/IP on %s:%d, bus ID 1-1', host, port)
            await server.serve_forever()
    finally:
        with contextlib.suppress(Exception):
            await chip.request(6)
        chip.writer.close()


if __name__ == '__main__':
    from model_ids import MODELS, model_id
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('model', type=model_id, choices=MODELS)
    parser.add_argument('--socket', type=int, default=13240)
    parser.add_argument('--port', type=int, default=3240)
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(message)s')
    try:
        asyncio.run(run(**vars(parser.parse_args())))
    except KeyboardInterrupt:
        pass
