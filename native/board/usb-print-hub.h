// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace standalone {
// High-speed hub for the ISP1763 printer path. System 3.15 probes two
// downstream ports and addresses the printer on port 2 using split PTDs.
class UsbPrintHub {
    using Byte = uint8_t;
    using Word = uint16_t;
    using enum neo_usb::handshake;
    using Pid = UsbPrinter::Pid;
    static constexpr Word Connect = 1, Enable = 2, Reset = 0x10, Power = 0x100;
    static constexpr unsigned PrinterPort = 2;
    std::array<Byte,32> response{};
    Word port = 0, changes = 0;
    Byte address = 0, nextAddress = 0;
    unsigned cursor = 0, size = 0, resetTicks = 0;
    bool rejected = false;

    void Reply(std::span<const Byte> data, Word maximum) {
        size = std::min<unsigned>(maximum,data.size());
        std::copy_n(data.begin(),size,response.begin());
    }
    void Setup(const Byte* bytes, UsbPrinter& printer) {
        constexpr Byte device[] = {18,1,0,2,9,0,1,64,0xff,0xff,0x63,0x17,0,1,0,0,0,1};
        constexpr Byte config[] = {9,2,25,0,1,1,0,0xe0,0,9,4,0,0,1,9,0,0,0,7,5,0x81,3,1,0,12};
        constexpr Byte hub[] = {9,0x29,2,1,0,10,0,0,0xff};
        Word value = bytes[2] | bytes[3]<<8, index = bytes[4] | bytes[5]<<8;
        Word maximum = bytes[6] | bytes[7]<<8;
        size = cursor = 0;
        rejected = false;
        nextAddress = address;
        switch(bytes[0]<<8 | bytes[1]) {
        case 0x8006:
            if(value == 0x100) Reply(device,maximum);
            else if(value == 0x200) Reply(config,maximum);
            else rejected = true;
            break;
        case 0xa006:
            if(value == 0x2900) Reply(hub,maximum);
            else rejected = true;
            break;
        case 0x0005: nextAddress = value & 127; break;
        case 0x0009: break;
        case 0x8000: case 0xa000: {
            constexpr Byte status[] = {0,0,0,0};
            Reply(std::span(status).first(bytes[0] == 0x80 ? 2 : 4),maximum);
            break;
        }
        case 0xa300: {
            if(!index || index > PrinterPort) { rejected = true; break; }
            Word state = index == PrinterPort ? port : port & Power;
            Word changed = index == PrinterPort ? changes : 0;
            const Byte status[] = {Byte(state),Byte(state>>8),Byte(changed),Byte(changed>>8)};
            Reply(status,maximum);
            break;
        }
        case 0x2303:
            if(index == 1 && value == 8) break;
            if(index != PrinterPort) { rejected = true; break; }
            if(value == 8) {
                port |= Power;
                if(printer.Attached()) { port |= Connect; changes |= Connect; }
            } else if(value == 4 && (port & Connect)) {
                port = (port & ~Enable) | Reset;
                resetTicks = 10;
            } else rejected = true;
            break;
        case 0x2301:
            if(index != PrinterPort) { rejected = true; break; }
            if(value >= 16 && value <= 20) changes &= ~(1u << (value-16));
            else if(value == 1) port &= ~Enable;
            else if(value == 8) port = 0;
            else rejected = true;
            break;
        default: rejected = true;
        }
    }
public:
    bool Routes(unsigned hub, unsigned downstream) const {
        return address && hub == address && downstream == PrinterPort && (port & Enable);
    }
    void Tick(UsbPrinter& printer) {
        if(resetTicks && !--resetTicks) {
            port = (port & ~Reset) | Enable;
            changes |= Reset;
            printer.ResetBus();
        }
    }
    neo_usb::reply Transfer(Pid pid, Byte addr, Byte endpoint, Byte* bytes,
                            Word count, UsbPrinter& printer) {
        if(addr != address) return {timeout};
        if(endpoint) {
            if(pid != Pid::In || endpoint != 1) return {stall};
            if(!changes || !count) return {nak};
            bytes[0] = 1u << PrinterPort;
            return {ack,1};
        }
        if(pid == Pid::Setup) {
            if(count != 8) return {pid_error};
            Setup(bytes,printer);
            return {ack,8};
        }
        if(rejected) return {stall};
        if(pid == Pid::Out) return {ack,count};
        if(!count) address = nextAddress;
        Word length = std::min<unsigned>(count,size-cursor);
        std::copy_n(response.begin()+cursor,length,bytes);
        cursor += length;
        return {ack,length};
    }
};
}
