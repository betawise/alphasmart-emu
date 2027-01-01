// SPDX-FileCopyrightText: 2026 Alpaxo Systems
// SPDX-License-Identifier: BSD-3-Clause
// Exercise the Neo device port without a firmware image.
#undef NDEBUG
#include <cassert>
#ifdef ALPHA_ISP1161
#include "neo_usb.h"
#else
#include "neo_isp1161.h"
#endif

int main() {
    using neo_usb::handshake;
#ifdef ALPHA_ISP1161
    standalone::NeoUsb chip;
    chip.legacy.emplace();
    auto irq = [&] { return chip.legacy->Interrupt(); };
    auto connected = [&] { return chip.legacy->Connected(); };
    auto tick = [&] { chip.legacy->Tick(); };
#else
    neo::isp1161 chip;
    auto irq = [&] { return chip.irq(); };
    auto connected = [&] { return chip.connected(); };
    auto tick = [&] { chip.tick_1ms(); };
#endif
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
    assert(irq() && read(0xc0) == 1 && irq());
    assert(chip.read(4) == 0 && !irq());
    write(0x20, 0x83);
    write(0x21, 0xc3);
    write(0x22, 0x83);
    write(0x23, 0xc3);
    write(0x2f, 0);
    assert(packet(8, 1, 3).status == handshake::ack);
    assert((read(0xd2) & 0x30) == 0x30 && irq());
    assert(read(0xc0) == 0x400 && chip.read(4) == 0 && irq());
    assert((read(0x52) & 0x20) && !irq());
    assert(read(0x12) == 3 && chip.read(4) == 0x0201 && chip.read(4) == 3);
    command(0x72);
    assert(read(0x12) == 0);
    assert(packet(8, 1, 3, 8).status == handshake::ack); // duplicate DATA0
    assert(!(read(0xd2) & 0x20) && !irq());
    assert(packet(8, 1, 65).status == handshake::data_overrun);
    command(0x43);
    assert(packet(9, 2, 64).status == handshake::stall);
    command(0x83);
    write(3, 3);
    chip.write(4, 0x0201);
    chip.write(4, 0xff03);
    command(0x63);
    assert(packet(9, 2, 64, 9).status == handshake::toggle_mismatch);
    assert(packet(9, 2, 2).status == handshake::data_overrun);
    assert(packet(9, 2, 64).size == 3 && result[2] == 3 && result[3] == 0);
    assert(packet(9, 2, 64).status == handshake::nak);
    assert(chip.upstream(4, 0xff, 7, 0, nullptr, nullptr, 0).status == handshake::ack);
    tick();
    assert(read(0xb4) == 0x7ff); // Explicit SOF, internal SOF clock disabled.
    assert(packet(0x11, 0, 0, 1).status == handshake::ack);
    tick();
    assert(read(0xb4) == 0);
    packet(5);
    assert(packet(16).size == 8 && result[6] == 1);
    assert(packet(8, 1, 1).status == handshake::timeout);
    tick();
    assert(read(0xb4) == 0);
    packet(6);
    assert(packet(16).size == 8 && result[6] == 0);
    tick();
    assert(read(0xb4) == 1);
    assert(packet(8, 1, 1).status == handshake::ack);
    packet(2);
    assert(!chip.vbus() && !connected() && packet(3).status == handshake::timeout);
    packet(1);
    assert(chip.vbus() && connected());
    command(0xf6);
    assert(chip.vbus() && !connected() && !irq());
}
