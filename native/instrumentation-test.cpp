// SPDX-License-Identifier: GPL-3.0-or-later
#include "instrumentation.h"
#include <memory>

using namespace standalone;

static void Require(bool condition, const char* reason) {
    if(!condition) throw std::runtime_error(reason);
}

int main() {
    auto cpu = std::make_unique<Instrumented>();
    cpu->Memory(0, 32, 0x30000);
    cpu->Memory(4, 32, 0x1000);
    cpu->Memory(0x1000, 16, 0x7007); // MOVEQ #7,D0
    cpu->Memory(0x1002, 16, 0x2f00); // MOVE.L D0,-(A7)
    cpu->Memory(0x1004, 16, 0x221f); // MOVE.L (A7)+,D1
    cpu->Memory(0x1006, 16, 0x60fe); // BRA.S *
    cpu->reset();
    auto poll = [](Board&) {};
    constexpr u32 stops[] = {0x1002, 0x1006};
    cpu->Run(100, stops, poll);
    Require(cpu->getPC() == 0x1002 && cpu->getD(0) == 7, "pre-instruction PC");
    cpu->BeginStack(0x2f000, 0x2ffff);
    cpu->Watch(true, 0x2ffff, 0x2ffff);
    cpu->Run(100, {}, poll);
    Require(cpu->hit && cpu->hit->address == 0x2fffe && cpu->hit->mask == 0xffff,
            "word write overlapping watched byte");
    Require(cpu->getPC() == 0x1004 && cpu->Memory(0x2fffc, 32) == 7,
            "watch interrupted long write");
    cpu->Watch(false, 0x2fffc, 0x2ffff);
    cpu->Run(100, {}, poll);
    Require(cpu->hit && !cpu->hit->write && cpu->getD(1) == 7, "read watch");
    Require(cpu->lowestSP == 0x2fffc && cpu->getSP() == 0x30000, "stack low water");
    cpu->Watch(true, 0x2001, 0x2001);
    cpu->write8(0x2000, 17);
    Require(!cpu->hit, "wrong byte lane");
    cpu->write8(0x2001, 42);
    Require(cpu->hit && cpu->hit->mask == 0xff && (cpu->hit->data & 255) == 42,
            "low byte write");
    cpu->Run(5, {}, poll);
    Require(!cpu->hit && cpu->board.ticks >= 5, "deadline without hit");
}
