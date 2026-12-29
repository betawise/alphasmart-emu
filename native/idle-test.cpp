// SPDX-License-Identifier: GPL-3.0-or-later
// Compare batched idle steps to Moira's unmodified stopped CPU.
#include "machine.h"
#include <memory>
#include <iostream>

using namespace standalone;

namespace {
void Require(bool ok, const char* reason) {
    if(!ok) throw std::runtime_error(reason);
}

void CheckFlashReads() {
    auto cpu = std::make_unique<Machine>();
    auto& board = cpu->board;
    board.classic = true;
    board.flash.resize(0x100000);
    board.flash[0] = 0x12;
    board.flash[1] = 0x34;
    board.flash.back() = 0x56;
    Require(cpu->read16(Flash) == 0x1234, "AS3000 array word");
    Require(cpu->read16(Flash + 0xfffff) == 0x56ff, "end of flash");
    board.ez.nor.Write(0, 0x90);
    Require(cpu->read16(Flash) == 0x8999, "AS3000 chip ID");
    board.ez.nor.Write(0, 0x70);
    Require(cpu->read16(Flash) == 0x8080, "AS3000 status on both lanes");
    board.ez.nor.Write(0, 0xff);
    Require(cpu->read16(Flash) == 0x1234, "AS3000 return to array");
}

void Prepare(Machine& cpu, bool classic) {
    cpu.board.classic = classic;
    cpu.write32(0, 0x30000);
    cpu.write32(4, 0x1000);
    cpu.write16(0x1000, 0x4e72); // STOP #$2000
    cpu.write16(0x1002, 0x2000);
    cpu.write32(0x46 * 4, 0x2000);
    cpu.write16(0x2000, 0x60fe);
    cpu.reset();
    cpu.Step();
    Require(cpu.isStopped(), "STOP failed");
    auto& board = cpu.board;
    board.vz.write_word(0xf300, 0x4000, 0xffff);
    board.vz.write_word(0xf306, 0xfffd, 0xffff);
    auto& timer = board.vz.timer_state(0);
    timer.ctl = 0x19; // Crystal, IRQ, enabled.
    timer.cmp = 72;
    board.fraction[0] = board.ClockHz() / 3;
    auto& other = board.vz.timer_state(1);
    other.ctl = 5; // SYSCLK / 16 with prescaler
    other.prer = 6;
    other.cmp = 13;
    if(classic) {
        board.ez.nor.Write(0x120, 0x40);
        board.ez.nor.Write(0x120, 0x5a);
        board.ez.d11.vbus = true;
        board.ez.d11.mode |= 0x10;
    }
}

void ReferenceStep(Machine& cpu) {
    auto& board = cpu.board;
    int level = board.vz.irq_at_level(6) ? 6 : 0;
    if(cpu.getIPL() != level) cpu.setIPL(level);
    auto before = cpu.getClock();
    cpu.execute();
    board.Advance(cpu.getClock() - before);
}

void Check(bool classic) {
    auto fast = std::make_unique<Machine>();
    auto slow = std::make_unique<Machine>();
    Prepare(*fast, classic);
    Prepare(*slow, classic);
    auto& a = fast->board;
    auto& b = slow->board;
    unsigned skips = 0;
    for(unsigned step = 0; step < 2000 && fast->isStopped(); ++step) {
        auto before = fast->getClock();
        fast->Step();
        if(fast->isStopped() && fast->getClock() - before > 2) ++skips;
        // Interrupt dispatch can change PC without advancing the clock.
        do {
            ReferenceStep(*slow);
        } while(slow->getClock() < fast->getClock());
        Require(fast->getClock() == slow->getClock() && fast->getPC() == slow->getPC() &&
                fast->isStopped() == slow->isStopped(), "CPU wake time");
        Require(a.ticks == b.ticks && a.crystalPhase == b.crystalPhase &&
                a.usbPhase == b.usbPhase && a.ez.d11.frame == b.ez.d11.frame &&
                a.vz.pending() == b.vz.pending(), "peripheral clock or interrupt");
        Require(a.ez.nor.pending == b.ez.nor.pending && a.flash[0x120] == b.flash[0x120],
                "flash completion");
        for(unsigned i = 0; i < 2; ++i) {
            Require(a.fraction[i] == b.fraction[i] &&
                    a.vz.timer_state(i).cnt == b.vz.timer_state(i).cnt &&
                    a.vz.timer_state(i).status == b.vz.timer_state(i).status, "timer drift");
        }
    }
    Require(skips && !fast->isStopped() && fast->getPC() == 0x2000, "no timer wake");
    if(classic) {
        Require(a.flash[0x120] == 0x5a && a.ez.d11.frame > 0, "flash or USB inactive");
        a.ez.d11.interrupts = 1;
        Require(a.IdleCycles() == 2, "new USB interrupt delayed");
        a.ez.d11.interrupts = 0;
    }
    a.fraction[0] = a.ClockHz();
    Require(a.IdleCycles() == 2, "expired timer");
}
}

int main() try {
    CheckFlashReads();
    Check(false);
    Check(true);
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
