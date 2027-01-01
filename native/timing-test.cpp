// SPDX-License-Identifier: GPL-3.0-or-later
#include "machine.h"
#include <iostream>
#include <memory>

using namespace standalone;

namespace {
// MC68000 User's Manual section 8, 16-bit bus without wait states.
// Table 8-4 ** raises ADD.L from six to eight for a register source.
// Tables 8-5, 8-7 and 8-9 cover SUBQ, ROL and Bcc respectively.
struct Timing {
    u16 opcode;
    unsigned cycles;
};

constexpr Timing loop[] = {
    {0xe798, 14}, // ROL.L #3,D0
    {0xd081, 8},  // ADD.L D1,D0
    {0x5381, 8},  // SUBQ.L #1,D1
    {0x6600, 10}  // BNE.W, taken
};

void Test(Machine& cpu) {
    constexpr unsigned start = 0x1000;
    cpu.Store<true>(6, start);
    unsigned pc = start;
    for(auto op : loop) {
        cpu.Store<true>(pc, op.opcode);
        pc += 2;
    }
    cpu.Store<true>(pc, 0xfff8);
    cpu.Start();
#ifdef MOIRA_68000_ONLY
    try {
        cpu.setModel(moira::CPUModel::M68010);
        throw std::runtime_error("68010 selection accepted");
    } catch(const std::invalid_argument&) {
        // Continue using the same machine to verify the failed switch was safe.
    }
#endif
    cpu.setD(0, 1);
    cpu.setD(1, 2);
    for(unsigned iteration = 0; iteration < 2; ++iteration) {
        for(auto op : loop) {
            if(cpu.getIRD() != op.opcode) throw std::runtime_error("unexpected opcode");
            unsigned expected = iteration && op.opcode == 0x6600 ? 12 : op.cycles;
            auto before = cpu.getClock();
            cpu.Step();
            auto elapsed = cpu.getClock() - before;
            if(elapsed != expected) {
                std::cerr << "Opcode " << std::hex << op.opcode << std::dec
                          << " expected " << expected << " cycles, got " << elapsed << '\n';
                throw std::runtime_error("68000 timing mismatch");
            }
        }
    }
    if(cpu.getD(0) != 81 || cpu.getD(1) || cpu.getPC() != pc + 2)
        throw std::runtime_error("loop result mismatch");
}

void BusTimeout() {
    auto cpu = std::make_unique<Machine>();
    cpu->board.classic = true;
    cpu->Store<true>(2, 0x3000);
    cpu->Store<true>(6, 0x1000);
    cpu->Store<true>(10, 0x1100); // Bus-error vector.
    cpu->Store<true>(0x1000, 0x3039); // MOVE.W $30000000,D0
    cpu->Store<true>(0x1002, 0x3000);
    cpu->Store<true>(0x1004, 0);
    cpu->Store<true>(0x1006, 0x60fe);
    cpu->Store<true>(0x1100, 0x60fe);
    cpu->Start();
    cpu->Step();
    if(cpu->getPC() != 0x1006 || (cpu->getD(0) & 0xffff) != 0xffff)
        throw std::runtime_error("disabled AS3000 timeout did not return open bus");
    cpu->Start();
    cpu->Store<false>(0xfffff000, 0x1c);
    auto before = cpu->getClock();
    cpu->Step();
    if(cpu->getPC() != 0x1100 || cpu->getSP() != 0x2ff2 ||
       cpu->Fetch<true>(0x2ff4) != 0x3000 || cpu->Fetch<true>(0x2ff6) != 0 ||
       cpu->getClock() - before < 128 || cpu->Fetch<false>(0xfffff000) != 0x9c)
        throw std::runtime_error("AS3000 timeout did not deliver a 68000 bus-error frame");
    cpu->Store<false>(0xfffff000, 0x9c);
    if(cpu->Fetch<false>(0xfffff000) != 0x1c)
        throw std::runtime_error("AS3000 timeout flag did not clear");

    cpu->Store<true>(0x1000, 0x13c0); // MOVE.B D0,$3000ffff
    cpu->Store<true>(0x1004, 0xffff);
    cpu->Start();
    const auto writeStart = cpu->getClock();
    cpu->Step();
    if(cpu->getPC() != 0x1100 || cpu->Fetch<true>(0x2ff4) != 0x3000 ||
       cpu->Fetch<true>(0x2ff6) != 0xffff || (cpu->Fetch<true>(0x2ff2) & 0x10) ||
       cpu->getClock() - writeStart < 128)
        throw std::runtime_error("AS3000 last aperture byte did not deliver a write fault");

    cpu->Store<false>(0xfffff000, 0x9c);
    cpu->Store<true>(0x1000, 0x3039); // MOVE.W $30010000,D0
    cpu->Store<true>(0x1002, 0x3001);
    cpu->Store<true>(0x1004, 0);
    cpu->Start();
    cpu->Step();
    if(cpu->getPC() != 0x1006 || (cpu->getD(0) & 0xffff) != 0xffff ||
       cpu->Fetch<false>(0xfffff000) != 0x1c)
        throw std::runtime_error("AS3000 aperture incorrectly extended beyond its last byte");
}

void RtcStopWake() {
    auto cpu = std::make_unique<Machine>();
    auto& board = cpu->board;
    cpu->Store<true>(2, 0x3000);
    cpu->Store<true>(6, 0x1000);
    cpu->Store<true>(4*0x44+2, 0x1100);
    cpu->Store<true>(0x1000, 0x4e72); // STOP #$2000
    cpu->Store<true>(0x1002, 0x2000);
    cpu->Store<true>(0x1004, 0x60fe);
    cpu->Store<true>(0x1100, 0x60fe);
    cpu->Start();
    cpu->write8(0xfffff300, 0x40);
    cpu->write16(0xfffffb10, 0x10); // One-second RTC interrupt.
    cpu->Step();
    cpu->RunUntil(Crystal);
    if(!cpu->isStopped() || !(board.vz.pending() & 0x10))
        throw std::runtime_error("masked RTC event did not remain pending in STOP");
    cpu->write16(0xfffff306, 0xffef);
    for(unsigned step = 0; step < 8 && cpu->getPC() != 0x1100; ++step) cpu->Step();
    if(cpu->getPC() != 0x1100 || cpu->isStopped())
        throw std::runtime_error("unmasked RTC did not wake STOP");
    cpu->write16(0xfffffb0e, 0x10);
    if(board.vz.pending() & 0x10) throw std::runtime_error("RTC wake interrupt did not clear");
}

void Watchdog() {
    auto cpu = std::make_unique<Machine>();
    auto& board = cpu->board;
    constexpr std::array<u8,8> vectors{0,3,0,0,0,0x40,0x10,0};
    std::copy(vectors.begin(),vectors.end(),board.flash.begin());
    board.flash[0x1000] = 0x60;
    board.flash[0x1001] = 0xfe;
    board.ram[0x1234] = 0x61;
    board.usb.AttachPrinter(true);
    board.vz.write_word(0xb0a, 1, 0xff);
    for(unsigned edge = 0; edge < 2*Crystal-1; ++edge) board.vz.advance_clk32();
    if(board.vz.watchdog_trip()) throw std::runtime_error("watchdog reset too early");
    board.vz.advance_clk32();
    board.ticks = 2*Crystal;
    cpu->Step();
    if(cpu->getPC() != 0x401000 || cpu->getSP() != 0x30000 || board.vz.watchdog_trip() ||
       board.ram[0x1234] != 0x61 || board.ticks != 2*Crystal || !board.usb.printer.Attached())
        throw std::runtime_error("Neo watchdog did not reset while preserving battery-backed state");
}
}

int main() try {
    auto cpu = std::make_unique<Machine>();
    Test(*cpu);
    BusTimeout();
    RtcStopWake();
    Watchdog();
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
