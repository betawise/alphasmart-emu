// SPDX-FileCopyrightText: 2026 Alpaxo Systems
// SPDX-License-Identifier: BSD-3-Clause
// Exercise the Neo device port without a firmware image.
#include "neo_isp1161.h"
#include <cassert>

int main() {
    using neo_usb::handshake;
    neo::isp1161 chip;
    auto command = [&](unsigned cmd) { chip.write(6, cmd); };
    auto write = [&](unsigned cmd, unsigned data) {
        command(cmd);
        chip.write(4, data);
    };
    auto read = [&](unsigned cmd) {
        command(cmd);
        return chip.read(4);
    };
    unsigned char data[64] = {1, 2, 3}, result[64]{};
    auto packet = [&](unsigned op, unsigned ep = 0, unsigned n = 0, unsigned flags = 0) {
        return chip.upstream(op, 0, ep, flags, data, result, n);
    };
    assert((read(0xb5) >> 8) == 0x61);
    write(0xb8, 9);
    assert(packet(3).status == handshake::timeout);
    packet(1);
    write(0xc2, 0x0f01);
    chip.write(4, 0);
    packet(3);
    assert(chip.irq() && read(0xc0) == 1 && chip.irq());
    assert(chip.read(4) == 0 && !chip.irq());
    write(0x20, 0x83);
    write(0x21, 0xc3);
    write(0x22, 0x83);
    write(0x23, 0xc3);
    write(0x2f, 0);
    assert(packet(8, 1, 3).status == handshake::ack);
    assert((read(0xd2) & 0x20) && chip.irq());
    assert(read(0xc0) == 0x400 && chip.read(4) == 0 && chip.irq());
    assert((read(0x52) & 0x20) && !chip.irq());
    assert(read(0x12) == 3 && chip.read(4) == 0x0201 && chip.read(4) == 3);
    command(0x72);
    assert(packet(8, 1, 3, 8).status == handshake::ack); // duplicate DATA0
    assert(!(read(0xd2) & 0x20));
    command(0x43);
    assert(packet(9, 2, 64).status == handshake::stall);
    command(0x83);
    write(3, 3);
    chip.write(4, 0x0201);
    chip.write(4, 0xff03);
    command(0x63);
    assert(packet(9, 2, 2).status == handshake::data_overrun);
    assert(packet(9, 2, 64).size == 3 && result[2] == 3 && result[3] == 0);
    assert(packet(9, 2, 64).status == handshake::nak);
    packet(5);
    assert(packet(8, 1, 1).status == handshake::timeout);
    packet(6);
    assert(packet(8, 1, 1).status == handshake::ack);
    command(0xf6);
    assert(chip.vbus() && !chip.connected() && !chip.irq());
}
