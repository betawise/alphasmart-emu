// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace neo_usb {
// DUSB wire status codes.
enum class handshake : uint8_t {
    ack = 0, nak = 1, stall = 2, timeout = 3, toggle_mismatch = 6,
    pid_error = 7, data_overrun = 9
};
struct reply { handshake status; uint16_t size = 0; };
}

#include "legacy-usb.h"
#include "usb-printer.h"
#include "isp1161-host.h"
#include "usb-print-hub.h"
#include "isp1763-host.h"
#include <optional>

namespace standalone {
// ISP1763A device port. The register interface and the cable exchange
// ownership of complete packets. The downstream controllers share a printer.
class NeoUsb {
    using Byte = uint8_t;
    using Word = uint16_t;
    using Result = neo_usb::reply;
    using enum neo_usb::handshake;
    static constexpr unsigned Setup = 16;
    static constexpr Word Stall = 1, Status = 2, Data = 4, Send = 8, Clear = 16;

    struct Bank {
        Word maximum = 64, kind = 0, control = 0, size = 0;
        unsigned position = 0;
        bool full = false, consumed = false, transmitted = false;
        bool drained = false;
        std::vector<Byte> bytes;

        void Release() {
            position = size = 0;
            full = consumed = false;
            bytes.clear();
        }
        Word Pop(bool drain) {
            if(position >= bytes.size()) return 0xffff;
            consumed = true;
            Word result = bytes[position++];
            if(position < bytes.size()) result |= Word(bytes[position++]) << 8;
            if(drain && position == bytes.size()) {
                Release();
                drained = true;
            }
            return result;
        }
        void Push(Word data) {
            if(full) return;
            transmitted = false;
            unsigned target = size ? size : maximum;
            for(unsigned shift : {0,8}) {
                if(bytes.size() < target) bytes.push_back(data >> shift);
            }
            if(bytes.size() == target) {
                full = true;
                size = target;
            }
        }
    };
    std::array<Bank,17> fifo;
    std::array<Word,128> reg{};
    bool power = false, suspended = false;
    Byte current = 0;
    bool pendingAddress = false;
    bool report = false;

    bool Online() const {
        return (reg[0] & 128) && (reg[0xe4/2] & 0x81) == 0x81;
    }
    unsigned Selected() const {
        unsigned n = reg[0x2c/2];
        return n & 32 ? Setup : n & 15;
    }
    void Interrupt(unsigned bit) {
        reg[0x18/2 + bit/16] |= 1 << (bit % 16);
    }
    void CommitAddress() {
        if(pendingAddress) current = reg[0] & 127;
        pendingAddress = false;
    }
    void Configure(Bank& bank, Word command) {
        // System 3.15 finishes a one-byte HID SET_REPORT by releasing
        // the consumed RX bank, without a separate EP0 status write.
        if(Selected() == 0 && (command & Clear) && bank.full) {
            if(report && command == (Data|Clear) && bank.size == 1 && bank.consumed)
                fifo[1].control |= Status;
            report = false;
        }
        // A PIO driver can finish a read and then issue CLBUF. The
        // original packet was already released by the final read. A
        // packet arriving between those cycles belongs to the next read.
        if(command & Clear) {
            if(!bank.drained) bank.Release();
            bank.drained = false;
        }
        bank.control = command & (Stall|Status|Data);
        // A host may consume an automatically validated packet between
        // the last FIFO write and VENDP. Never publish it again as a ZLP.
        if((command & Send) && !bank.transmitted) bank.full = true;
    }

    Result Transfer(unsigned index, bool input, const Byte* source, Byte* dest, Word length) {
        auto& bank = fifo[index];
        if(bank.control & Stall) return {stall};
        if(index < 2) {
            if((bank.control & Status) && (input || !length)) {
                bank.control &= ~Status;
                if(input) CommitAddress();
                return {ack};
            }
            if(!(bank.control & Data)) return {nak};
        } else if(index != Setup && !(bank.kind & 8)) return {nak};
        if(input != bank.full) return {nak};
        if(input) {
            if(!dest || length < bank.size || bank.size > bank.bytes.size()) return {nak};
            length = bank.size;
            std::copy_n(bank.bytes.begin(), length, dest);
            bank.Release();
            bank.transmitted = true;
            if(index == 1 && !length) CommitAddress();
        } else {
            if(length > bank.maximum) return {nak};
            if(length && !source) return {pid_error};
            bank.Release();
            if(length) bank.bytes.assign(source, source+length);
            bank.size = length;
            bank.full = true;
        }
        Interrupt(index == Setup ? 8 : 10 + index);
        return {ack,length};
    }

public:
    std::optional<LegacyUsb> legacy;
    Isp1161Host legacyHost;
    Isp1763Host host;
    UsbPrinter printer;
    NeoUsb() {
        reg[0x2c/2] = 32;
        reg[0x70/2] = 0x6320;
        reg[0x72/2] = 0x17;
        reg[0x80/2] = 0x1e;
        reg[0xe4/2] = 0x8086;
        reg[0xd4/2] = 64;
        for(unsigned port : {0xa6,0xac,0xb2}) reg[port/2] = 0xffff;
    }
    bool vbus() const { return legacy ? legacy->power : power; }
    bool controller_interrupt() const {
        if(legacy) return legacyHost.Interrupt();
        return ((reg[6] & 8) && ((reg[10] & reg[12]) || (reg[11] & reg[13]))) ||
               ((reg[0xb6/2] & 1) && host.Interrupt());
    }
    void AttachPrinter(bool attached) {
        if(printer.Attached() == attached) return;
        printer.Attach(attached);
        if(!legacy) host.Attach(attached);
    }
    void tick_1ms() {
        if(legacy) {
            legacy->Tick();
            legacyHost.Tick(printer);
        } else {
            host.Tick(printer,reg);
        }
        if(power && !suspended && Online()) reg[0x74/2] = (reg[0x74/2]+1) % 2048;
    }

    Word read(unsigned port) {
        if(legacy) return port == 0 ? legacyHost.Read() : legacy->Read(port);
        if(port >= 256 || port % 2) return 0xffff;
        Word hostValue;
        if(host.Read(port,hostValue)) return hostValue;
        auto& bank = fifo[Selected()];
        switch(port) {
        case 0x04: return bank.maximum;
        case 0x08: return bank.kind;
        case 0x0c: return reg[6] | (power ? 256 : 0);
        case 0x1c: return bank.size;
        case 0x1e: return Selected() < 2 || Selected() == Setup ? 0xffff : bank.full;
        case 0x20: return bank.Pop(Selected() >= 2 && Selected() < Setup);
        case 0x28: return bank.control;
        case 0xe6: return reg[0xe4/2];
        default: return reg[port/2];
        }
    }
    void write(unsigned port, Word value, Word mask = 65535) {
        if(legacy) {
            if(mask != 65535) return;
            if(port == 0) legacyHost.Write(value,printer);
            else if(port == 2) legacyHost.Select(value);
            else legacy->Write(port,value);
            return;
        }
        if(port >= 256 || port % 2) return;
        if(host.Write(port,value,mask,printer)) return;
        auto& bank = fifo[Selected()];
        Word& slot = reg[port/2];
        Word bits = value & mask;
        Word merged = (slot & ~mask) | bits;
        switch(port) {
        case 0: slot = merged & 255; pendingAddress = true; break;
        case 0x04: {
            unsigned capacity = bits & 2047;
            unsigned total = capacity;
            for(auto& other : fifo) if(&other != &bank) total += other.maximum;
            if(capacity && capacity <= 1024 && total <= 4096) {
                bank.maximum = capacity;
                bank.Release();
            }
            break;
        }
        case 0x08: bank.kind = bits & 31; break;
        case 0x0c: slot = merged & 0x2fc; break;
        case 0x18: case 0x1a: slot &= ~bits; break;
        case 0x1c:
            bank.Release();
            bank.transmitted = false;
            bank.size = std::min<Word>(bits, bank.maximum);
            break;
        case 0x20: if(Selected() & 1) bank.Push(value); break;
        case 0x28: Configure(bank,bits); break;
        case 0x2c:
            slot = bits & 47;
            fifo[Selected()].position = 0;
            fifo[Selected()].drained = false;
            break;
        case 0x70: case 0x72: break;
        case 0x84: slot = merged & 0x9f; break;
        case 0xb8:
            if(bits & 1) {
                bool cable = power;
                auto mounted = std::move(printer);
                *this = NeoUsb();
                power = cable;
                printer = std::move(mounted);
                printer.ResetBus();
            } else if(bits & 4) {
                host = {};
                reg[0xb2/2] = reg[0xac/2] = reg[0xa6/2] = 0xffff;
                printer.ResetBus();
            }
            break;
        case 0xe4: slot |= bits; break;
        case 0xe6: reg[0xe4/2] &= ~bits; break;
        default: slot = merged;
        }
    }

    Result upstream(Byte op, Byte address, Byte endpoint, Byte flags, const Byte* out, Byte* in, Word n) {
        if(legacy) return legacy->Packet(op,address,endpoint,flags,out,in,n);
        if(op == 16) {
            if(!in) return {pid_error};
            Byte state[] = {power, power && Online(), current, 0, 0, controller_interrupt(), suspended, 0};
            std::copy_n(state, 8, in);
            return {ack,8};
        }
        if(op == 1 || op == 2) {
            power = op == 1;
            suspended = report = pendingAddress = false;
            if(power) Interrupt(7);
            return {ack};
        }
        if(!power || !Online()) return {timeout};
        switch(op) {
        case 3:
            fifo = {};
            current = reg[0] = 0;
            report = pendingAddress = false;
            reg[10] &= 1;
            reg[11] = 0;
            Interrupt(0);
            return {ack};
        case 4: tick_1ms(); return {ack};
        case 5: case 6: suspended = op == 5; return {ack};
        }
        if(suspended || current != address) return {timeout};
        if(endpoint > 7) return {stall};
        if(op == 7) {
            if(endpoint || !out || n != 8) return {stall};
            for(unsigned i : {0u,1u,Setup}) {
                fifo[i].Release();
                fifo[i].control = 0;
            }
            report = (out[0] & 0xfe) == 32 && out[1] == 9 && out[3] == 2 &&
                     out[6] == 1 && !out[7];
            return Transfer(Setup,false,out,in,n);
        }
        if(op != 8 && op != 9) return {pid_error};
        return Transfer(2*endpoint + (op == 9), op == 9, out, in, n);
    }
};
}
