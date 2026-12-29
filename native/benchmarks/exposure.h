// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "index.h"
#include <cstdio>

// Count candidates before Moira executes (or takes a pending interrupt).
// Aggregate across all machines in the acceptance process. Never log ROM
// contents, user data or guest addresses.
namespace standalone {
struct Exposure {
    unsigned long long samples = 0, unlkSP = 0, unlkFP = 0, indexed = 0, skipped = 0;
    unsigned long long decimal = 0, shifts = 0, extendSP = 0, movemSelf = 0, jsrSP = 0;
    unsigned long long div = 0, overflow = 0, zero = 0, otherDiv = 0, reservedSR = 0;

    template<class CPU>
    void Sample(CPU& cpu, uint32_t flashBase) {
        ++samples;
        auto op = cpu.getIRD();
        auto ext = cpu.getIRC();
        unlkSP += op == 0x4e5f;
        unlkFP += op == 0x4e5e;
        jsrSP += op == 0x4e97;
        decimal += (op & 0xf1f0) == 0xc100 || (op & 0xf1f0) == 0x8100 || (op & 0xffc0) == 0x4800;
        shifts += (op & 0xffc0) == 0xe0c0 || (op & 0xffc0) == 0xe1c0 || (op & 0xffc0) == 0xe2c0;
        if((op & 0xf1f8) == 0xd108 || (op & 0xf1f8) == 0x9108)
            extendSP += (op & 7) == 7 || ((op >> 9) & 7) == 7;
        if((op & 0xffb8) == 0x48a0) movemSelf += bool(ext & (128 >> (op & 7)));
        if(op == 0x80c1) { // DIVU.W D1,D0 in both observed firmware paths
            ++div;
            unsigned divisor = cpu.getD(1) & 65535;
            if(!divisor) ++zero;
            else if((cpu.getD(0) >> 16) >= divisor) ++overflow;
        } else if((op & 0xf0c0) == 0x80c0) {
            ++otherDiv;
        }
        if(op == 0x46c0) reservedSR += bool(cpu.getD(0) & 0x58e0);
        if(op == 0x46fc || op == 0x007c || op == 0x0a7c || op == 0x4e72)
            reservedSR += bool(ext & 0x58e0);
        VisitIndexes(op, [&](unsigned offset) {
            if(offset == 1) {
                indexed += bool(ext & 0x700);
                return;
            }
            // Avoid bus callbacks with read side effects.
            auto address = cpu.getPC() + offset * 2;
            auto& b = cpu.board;
            if(address < b.ram.size() - 1) indexed += bool(b.ram[address] & 7);
            else if(address >= flashBase && address - flashBase < b.flash.size() - 1)
                indexed += bool(b.flash[address - flashBase] & 7);
            else ++skipped;
        });
    }

    ~Exposure() {
        std::fprintf(stderr, "samples=%llu unlkSP=%llu unlkFP=%llu nonbrief=%llu skipped=%llu "
                    "decimal=%llu shifts=%llu extendSP=%llu movemSelf=%llu jsrSP=%llu "
                    "div=%llu overflow=%llu zero=%llu otherDiv=%llu reservedSR=%llu\n",
                    samples, unlkSP, unlkFP, indexed, skipped, decimal, shifts, extendSP,
                    movemSelf, jsrSP, div, overflow, zero, otherDiv, reservedSR);
    }
};
inline Exposure exposure;
} // namespace standalone
