// SPDX-License-Identifier: GPL-3.0-or-later
#include "neo_usb.h"
#include <cstdio>
#include <stdexcept>

namespace {
using neo_usb::handshake;
using standalone::NeoUsb;

void Check(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}

void Connect(NeoUsb& usb) {
    usb.upstream(1, 0, 0, 0, nullptr, nullptr, 0);
    usb.write(0xe4, 0x81);
    usb.write(0, 0x80);
}

void TestControl() {
    NeoUsb usb;
    Connect(usb);
    uint8_t report[] = {0x20, 9, 0, 2, 1, 0, 1, 0};
    uint8_t data = 0x37, reply[64]{};
    auto request = [&] {
        Check(usb.upstream(7, 0, 0, 0, report, reply, 8).status == handshake::ack, "SETUP");
        usb.write(0x2c, 0);
        usb.write(0x28, 0x10);
        usb.write(0x28, 4);
        Check(usb.upstream(8, 0, 0, 0, &data, reply, 1).status == handshake::ack, "report");
    };
    auto status = [&] { return usb.upstream(9, 0, 0, 0, nullptr, reply, 64); };
    request();
    Check(status().status == handshake::nak, "premature status");
    usb.write(0x28, 0x14);
    Check(status().status == handshake::nak, "unread report");
    request();
    Check((usb.read(0x20) & 255) == data, "report data");
    Check(status().status == handshake::nak, "status before FIFO release");
    usb.write(0x2c, 0x20); // Firmware reselects EP0 before issuing CLBUF.
    usb.write(0x2c, 0);
    usb.write(0x28, 0x14);
    auto result = status();
    Check(result.status == handshake::ack && result.size == 0, "status IN");
    Check(status().status == handshake::nak, "duplicate status");
    request();
    usb.read(0x20);
    report[0] = 0x40; // a new, unrelated vendor request cancels the old transfer
    request();
    usb.read(0x20);
    usb.write(0x28, 0x14);
    Check(status().status == handshake::nak, "unrelated control transfer");
}

void TestLegacy() {
    NeoUsb usb;
    usb.legacy.emplace();
    auto command = [&](unsigned v) { usb.write(6, v); };
    auto configure = [&](unsigned op, unsigned value) {
        command(op);
        usb.write(4, value);
    };
    command(0xb5);
    Check(usb.read(4)==0x6123, "legacy controller ID");
    configure(0xb8,9);
    configure(0xc2,1);
    usb.write(4,0);
    usb.upstream(1,0,0,0,nullptr,nullptr,0);
    usb.upstream(3,0,0,0,nullptr,nullptr,0);
    Check(usb.legacy->Interrupt() && !usb.controller_interrupt(), "legacy GPIO interrupt");
    command(0xc0);
    Check(usb.read(4)==1 && usb.read(4)==0 && !usb.legacy->Interrupt(), "legacy IRQ ack");
    configure(0x22,0x83);
    uint8_t data[] = {7, 8, 9};
    auto send = [&] { return usb.upstream(8,0,1,0,data,nullptr,3).status; };
    Check(send()==handshake::ack && send()==handshake::nak, "legacy FIFO ownership");
    command(0x12);
    Check(usb.read(4)==3 && usb.read(4)==0x807 && usb.read(4)==9, "legacy FIFO packing");
    command(0x72);
    Check(send()==handshake::ack, "legacy FIFO release");
}

void TestFifos() {
    NeoUsb usb;
    Connect(usb);
    uint8_t bytes[] = {0x12, 0x34, 0x56};
    uint8_t output[64]{};
    auto send = [&] { return usb.upstream(8, 0, 1, 0, bytes, output, 3).status; };
    auto receive = [&] { return usb.upstream(9, 0, 2, 0, nullptr, output, 64); };

    usb.write(0x2c, 2);
    usb.write(0x08, 10);
    Check(send() == handshake::ack && usb.read(0x20) == 0x3412, "OUT word");
    Check(send() == handshake::nak, "unread OUT tail overwritten");
    Check((usb.read(0x20) & 255) == 0x56, "odd OUT tail");
    Check(send() == handshake::ack, "drained OUT FIFO still full");

    usb.write(0x28, 16);
    Check(usb.read(0x1e) && usb.read(0x20) == 0x3412, "late CLBUF lost the next OUT");
    usb.write(0x2c, 2);
    usb.write(0x28, 16);
    Check(!usb.read(0x1e), "explicit discard did not release OUT");

    usb.write(0x2c, 5);
    usb.write(0x08, 10);
    usb.write(0x1c, 3);
    usb.write(0x20, 0x3412);
    Check(receive().status == handshake::nak, "premature short IN");
    usb.write(0x20, 0xff56);
    auto result = receive();
    Check(result.status == handshake::ack && result.size == 3 &&
          std::equal(bytes, bytes+3, output), "short IN data");
    usb.write(0x28, 8);
    Check(receive().status == handshake::nak, "late VENDP duplicated an IN");
    usb.write(0x1c, 0);
    usb.write(0x28, 8);
    result = receive();
    Check(result.status == handshake::ack && !result.size, "explicit zero-length IN");
    for(unsigned i=0; i<31; ++i) usb.write(0x20, i);
    Check(receive().status == handshake::nak, "premature full IN");
    usb.write(0x20, 0x1234);
    result = receive();
    Check(result.status == handshake::ack && result.size == 64 &&
          output[62] == 0x34 && output[63] == 0x12, "full IN data");
}
}

int main() try {
    TestControl();
    TestFifos();
    TestLegacy();
    NeoUsb usb;
    Connect(usb);
    usb.upstream(2,0,0,0,nullptr,nullptr,0);
    uint8_t status[8]{};
    usb.upstream(16,0,0,0,nullptr,status,8);
    Check(!status[0] && !status[1], "disconnected port still online");
    puts("PASS Neo USB control status and FIFO ownership");
} catch(const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
