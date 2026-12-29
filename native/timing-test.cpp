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
}

int main() try {
    auto cpu = std::make_unique<Machine>();
    Test(*cpu);
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
