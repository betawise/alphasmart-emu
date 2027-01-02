// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace standalone {
// ISP1161A1 PIO host: OHCI root hub and on-chip ATL buffer (Philips
// ISP1161A1 Rev. 03 §§9.3, 10.3, 10.6). ITL/DMA are not used for printing.
class Isp1161Host {
    using Word = uint16_t;
    using Dword = uint32_t;
    static constexpr unsigned Port = 0x15, TransferCount = 0x22, Interrupts = 0x24;
    static constexpr unsigned AtlLength = 0x2b, BufferStatus = 0x2c;
    static constexpr Dword Connect = 1, Enable = 2, Reset = 0x10, Power = 0x100;
    static constexpr Dword ConnectChange = 0x10000, ResetChange = 0x100000;
    static constexpr Word AtlFull = 4, AtlDone = 0x20, AtlInterrupt = 2;
    std::array<Dword,0x2d> regs{};
    std::array<uint8_t,4096> atl{};
    unsigned command = 0xff, cursor = 0, written = 0, resetTicks = 0;
    Word low = 0;

    void RootChange() {
        regs[3] |= 0x40;
    }
    void RefreshPort(bool attached) {
        auto& port = regs[Port];
        if(regs[0x12] & 0x200) port |= Power; // HcRhDescriptorA.NPS
        bool connected = attached && (port & Power);
        if(bool(port & Connect) == connected) return;
        if(connected) port |= Connect;
        else port &= ~(Connect|Enable|Reset);
        port |= ConnectChange;
        RootChange();
    }
    void WriteRegister(unsigned index, Dword value, UsbPrinter& printer) {
        if(index == 3 || index == Interrupts) { regs[index] &= ~value; return; }
        if(index == 4) { regs[4] |= value; return; }
        if(index == 5) { regs[4] &= ~value; return; }
        if(index == 2 && (value & 1)) { *this = {}; printer.ResetBus(); return; }
        if(index == 0x14 || index == Port) {
            auto& port = regs[Port];
            if(index == Port) {
                port &= ~(value & 0x1f0000);
                if(value & 1) port &= ~Enable;
                if((value & Enable) && (port & Connect)) port |= Enable;
                if((value & Reset) && (port & Connect)) {
                    port = (port & ~Enable) | Reset;
                    resetTicks = 10;
                }
                if(value & Power) port |= Power;
                if(value & 0x200) port &= ~Power;
            } else {
                if(value & 0x10000) port |= Power;
                if(value & 1) port &= ~Power;
            }
            RefreshPort(printer.Attached());
            return;
        }
        regs[index] = index == 0x12 ? (value & ~255u) | 2 : value;
        if(index == AtlLength) regs[BufferStatus] = 0;
    }

    bool ServiceDescriptor(uint8_t* data, unsigned total, UsbPrinter& printer) {
        unsigned count = data[0] | ((data[1]&3)<<8);
        unsigned maximum = data[2] | ((data[3]&3)<<8);
        unsigned direction = (data[5]>>2)&3;
        bool toggle = data[1]&4;
        if(count > total || !maximum || direction > 2 || (data[6]&128)) {
            data[1] = 0x60;
            return true;
        }
        auto pid = direction == 0 ? UsbPrinter::Pid::Setup : direction == 1 ? UsbPrinter::Pid::Out : UsbPrinter::Pid::In;
        unsigned cc = 0;
        do {
            Word requested = std::min(maximum,total-count);
            auto result = printer.Transfer(pid,data[6]&127,data[3]>>4,toggle,data+8+count,requested);
            using enum neo_usb::handshake;
            switch(result.status) {
            case nak:
                data[0] = count;
                data[1] = (count>>8) | (toggle ? 4 : 0) | 8;
                return false;
            case ack:
                count += result.size;
                toggle = !toggle;
                if(result.size < requested) cc = 9; // Short IN.
                break;
            case stall: cc = 4; break;
            case timeout: cc = 5; break;
            case toggle_mismatch: cc = 3; break;
            default: cc = 6; break;
            }
        } while(!cc && count < total);
        data[0] = count;
        data[1] = (count>>8) | (toggle ? 4 : 0) | (cc<<4);
        return true;
    }

public:
    Isp1161Host() {
        regs[0] = 0x10;
        regs[0x12] = 2; // Two root ports; only one is connected on Neo.
        regs[0x27] = 0x6123;
        regs[Interrupts] = 0x40; // Clock ready.
    }
    Dword InterruptStatus() const {
        return regs[Interrupts] |
            ((regs[4] & 0x80000000) && (regs[3] & regs[4]) ? 8 : 0);
    }
    bool Interrupt() const { return (regs[0x20] & 1) && (InterruptStatus() & regs[0x25]); }
    void Select(Word value) { command = value & 255; cursor = 0; }
    Word Read() {
        if(command == 0x41) {
            if(cursor+1 >= atl.size()) return 0xffff;
            Word result = atl[cursor] | atl[cursor+1]<<8;
            cursor += 2;
            if(cursor >= regs[TransferCount]) regs[BufferStatus] &= ~(AtlDone|AtlFull);
            return result;
        }
        if(command >= regs.size()) return 0xffff;
        if(command == Interrupts) return InterruptStatus();
        return cursor++ == 0 ? regs[command] : regs[command] >> 16;
    }
    void Write(Word value, UsbPrinter& printer) {
        if(command == 0xc1) {
            if(cursor+1 >= atl.size()) return;
            atl[cursor++] = value;
            atl[cursor++] = value>>8;
            if(cursor >= regs[TransferCount]) {
                written = cursor;
                regs[BufferStatus] = AtlFull;
                regs[Interrupts] |= 4;
            }
            return;
        }
        if(!(command & 0x80)) return;
        unsigned index = command & 0x7f;
        if(index >= regs.size()) return;
        if(index == 0x29 && value == 0xf6) {
            *this = {};
            printer.ResetBus();
        } else if(index > 0x16) WriteRegister(index,value,printer);
        else if(!cursor++) low = value;
        else WriteRegister(index,low | Dword(value)<<16,printer);
    }
    void Tick(UsbPrinter& printer) {
        RefreshPort(printer.Attached());
        if(resetTicks && !--resetTicks) {
            regs[Port] = (regs[Port] & ~Reset) | ResetChange;
            if(regs[Port] & Connect) regs[Port] |= Enable;
            printer.ResetBus();
            RootChange();
        }
        if((regs[1]&0xc0) != 0x80) return;
        regs[0x0f] = (regs[0x0f]+1)&0xffff;
        regs[Interrupts] |= 1; // SOF/ITL interrupt.
        if(regs[BufferStatus] != AtlFull || (regs[Port]&(Connect|Enable)) != (Connect|Enable)) return;
        bool complete = true;
        for(unsigned pos = 0; pos+8 <= written;) {
            auto* descriptor = atl.data()+pos;
            unsigned total = descriptor[4] | ((descriptor[5]&3)<<8);
            bool last = descriptor[3]&8;
            unsigned end = pos+8+((total+3)&~3u);
            // Firmware omits the payload reservation for a final IN PTD.
            if(end > atl.size() || (end > written && (!last || ((descriptor[5]>>2)&3) != 2))) break;
            if(descriptor[1]&8) complete &= ServiceDescriptor(descriptor,total,printer);
            if(last) break;
            pos = end;
        }
        if(complete) {
            regs[BufferStatus] |= AtlDone;
            regs[Interrupts] |= AtlInterrupt;
            regs[3] |= 2;
        }
    }
};
}
