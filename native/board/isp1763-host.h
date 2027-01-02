// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <utility>

namespace standalone {
// ISP1763 root port and asynchronous PTDs. See the AlphaSmart MAME
// neo_isp1763.h reference and NXP ISP1763A §10.1 and §10.4.
class Isp1763Host {
    using Word = uint16_t;
    using Dword = uint32_t;
    static constexpr Word Connect = 1, Change = 2, Enable = 4;
    static constexpr Word Reset = 0x100, Power = 0x1000;
    std::array<uint8_t,24*1024> memory{};
    UsbPrintHub hub;
    Word port = 0, pointer = 0, irq = 0, mask = 0, atlDone = 0, intDone = 0;
    unsigned connectTicks = 0, resetTicks = 0;

    Dword Load(unsigned offset) const {
        Dword value = 0;
        for(unsigned i = 0; i < 4; ++i) value |= Dword(memory[offset+i]) << (8*i);
        return value;
    }
    void Store(unsigned offset, Dword value) {
        for(unsigned i = 0; i < 4; ++i) memory[offset+i] = value >> (8*i);
    }

public:
    bool Interrupt() const { return irq & mask; }
    void Attach(bool attached) {
        if(!attached && (port & Connect)) {
            port = (port & ~(Connect|Enable|Reset)) | Change;
            irq |= 0x10;
        }
        connectTicks = attached && (port & Power) ? 20 : 0;
        if(!attached) resetTicks = 0;
    }
    bool Read(unsigned reg, Word& value) {
        switch(reg) {
        case 0xa0: value = port | ((port & Connect) ? 0x800 : 0); break;
        case 0xaa: value = std::exchange(intDone,0); break;
        case 0xb0: value = std::exchange(atlDone,0); break;
        case 0xc4: value = pointer; break;
        case 0xc6:
            value = 0xffff;
            if(pointer < memory.size()-1) {
                value = memory[pointer] | memory[pointer+1]<<8;
                pointer += 2;
            }
            break;
        case 0xd4: value = irq | 0x40; break;
        case 0xd6: value = mask; break;
        default: return false;
        }
        return true;
    }
    bool Write(unsigned reg, Word value, Word lanes, UsbPrinter& printer) {
        auto merge = [&](Word& target) { target = (target & ~lanes) | (value & lanes); };
        switch(reg) {
        case 0xa0: {
            Word old = port;
            port = (old & ~(lanes & 0x13f8)) | (value & lanes & 0x13f8);
            port &= ~(value & lanes & Change);
            if(!(port & Power)) {
                port &= ~(Connect|Change|Enable|Reset);
                connectTicks = resetTicks = 0;
                printer.ResetBus();
                hub = {};
            } else {
                if(!(old & Power) && printer.Attached()) connectTicks = 20;
                if(port & Reset) {
                    port &= ~Enable;
                    resetTicks = 10;
                }
            }
            break;
        }
        case 0xc4: merge(pointer); break;
        case 0xc6:
            if(pointer < memory.size()-1) {
                memory[pointer++] = value;
                memory[pointer++] = value >> 8;
            }
            break;
        case 0xd4: irq &= ~(value & lanes); break;
        case 0xd6: merge(mask); break;
        default: return false;
        }
        return true;
    }
    void Tick(UsbPrinter& printer, std::array<Word,128>& regs) {
        if(connectTicks && !--connectTicks) {
            port |= Connect | Change;
            irq |= 0x10;
        }
        if(resetTicks && !--resetTicks) {
            printer.ResetBus();
            hub = {};
            port = (port & ~Reset) | Change | ((port & Connect) ? Enable : 0);
            irq |= 0x10;
        }
        if((port & (Power|Connect|Enable)) != (Power|Connect|Enable) ||
           !(regs[0x8c/2] & regs[0x9c/2] & 1)) return;
        hub.Tick(printer);
        if(regs[0xba/2] & 1) Service(printer,regs[0xb2/2],atlDone,0xc00,0x100);
        if(regs[0xba/2] & 2) Service(printer,regs[0xac/2],intDone,0x800,0x80);
    }
private:
    void Service(UsbPrinter& printer, Word& skip, Word& done, unsigned table, Word interrupt) {
        for(unsigned slot = 0; slot < 16; ++slot) {
            Word bit = Word(1u << slot);
            if(skip & bit) continue;
            unsigned base = table + slot*32;
            auto w0 = Load(base), w1 = Load(base+4), w2 = Load(base+8), w3 = Load(base+12);
            if(!(w0 & 1) || !(w3 & 0x80000000)) continue;
            unsigned total = (w0>>3)&0x7fff, maximum = (w0>>18)&0x7ff;
            unsigned offset = 0x400 + ((w2>>8)&0xffff)*8, count = w3&0x7fff;
            unsigned code = (w1>>10)&3;
            if(!maximum || maximum > 1024 || count > total || code > 2 ||
               (total && (offset < 0x1000 || offset+total > memory.size()))) continue;
            auto pid = code == 2 ? UsbPrinter::Pid::Setup : code == 1 ? UsbPrinter::Pid::In : UsbPrinter::Pid::Out;
            Word requested = std::min(maximum,total-count);
            uint8_t empty = 0;
            using enum neo_usb::handshake;
            auto address = (w1>>3)&127, ep = ((w0>>31)&1)|((w1&7)<<1);
            auto* bytes = requested ? &memory[offset+count] : &empty;
            neo_usb::reply result{timeout};
            if(!(w1 & 0x4000))
                result = hub.Transfer(pid,address,ep,bytes,requested,printer);
            else if(hub.Routes(w1>>25,(w1>>18)&127))
                result = printer.Transfer(pid,address,ep,w3&0x02000000,bytes,requested);
            if(result.status == nak) continue;
            bool failed = result.status != ack || result.size > requested;
            if(!failed) {
                count += result.size;
                w3 = ((w3 & ~0x7fffu) | count) ^ 0x02000000;
            }
            if(failed || count == total || (pid == UsbPrinter::Pid::In && result.size < requested)) {
                w3 &= ~0x80000000u;
                if(failed) w3 |= 0x40000000;
                Store(base,w0 & ~1u);
                skip |= bit;
                done |= bit;
                irq |= interrupt;
            }
            Store(base+12,w3);
        }
    }
};
}
