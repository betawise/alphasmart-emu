// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace standalone {
// ISP1161 device port. Single-buffer, non-isochronous endpoints only.
// The two directions of endpoint zero have separate FIFO indices.
struct LegacyUsb {
    using Byte = uint8_t;
    using Word = uint16_t;
    using enum neo_usb::handshake;
    struct Pipe {
        std::array<Byte,64> data{};
        Word size = 0;
        Byte config = 0;
        bool full = false, setup = false, halt = false, toggle = false;
    };
    std::array<Pipe,16> pipes{};
    Byte command = 0, host = 0, active = 0, address = 0;
    Word mode = 0, pins = 0, scratch = 0, hostScratch = 0, frame = 0;
    unsigned cursor = 0;
    uint32_t pending = 0, enabled = 0, snapshot = 0;
    bool power = false, suspended = false, clocked = false;

    bool Connected() const { return power && ((mode & 1) || (pins & 0x4000)); }
    bool Interrupt() const { return (mode & 8) && (pending & enabled); }

    void Tick() {
        if(Connected() && clocked && !suspended) {
            frame = (frame + 1) & 0x7ff;
            pending |= 0x10;
        }
    }

    Word Read(unsigned port) {
        if(port==0 && host==0x27) return 0x6123;
        if(port==0 && host==0x28) return hostScratch;
        if(port!=4) return 0xffff;
        auto& p = pipes[command&15];
        unsigned index = cursor++;
        switch(command>>4) {
        case 1:
            if(!p.full) return 0;
            if(!index) return p.size;
            if(index>32 || 2*index-2 >= p.size) return 0;
            return p.data[2*index-2] | (2*index-1 < p.size ? p.data[2*index-1]<<8 : 0);
        case 3: return p.config;
        case 5:
            pending &= ~(0x100u << (command&15));
            [[fallthrough]];
        case 13: return (p.halt ? 128:0) | (p.full ? 32:0) | (p.toggle ? 16:0) | (p.setup ? 4:0);
        }
        switch(command) {
        case 0xb3: return scratch;
        case 0xb4: return frame;
        case 0xb5: return 0x6123;
        case 0xb7: return address;
        case 0xb9: return mode;
        case 0xbb: return pins;
        case 0xc0:
        case 0xc3:
            if(!index) return snapshot;
            if(command==0xc0) pending &= ~(snapshot & 0x5b);
            return snapshot>>16;
        default: return 0xffff;
        }
    }

    void Write(unsigned port, Word data) {
        if(port==0 && host==0xa8) hostScratch=data;
        if(port==2) host=data;
        if(port==6) {
            command=data;
            cursor=0;
            auto& p=pipes[command&15];
            switch(command>>4) {
            case 4: p.halt=true; break;
            case 6: p.full=p.size<=64; break;
            case 7: p.full=p.setup=false; break;
            case 8: p.full=p.halt=p.toggle=false; break;
            }
            if(command==0xc0) snapshot=pending;
            if(command==0xc3) snapshot=enabled;
            if(command==0xf6) {
                pipes={};
                active=address=mode=pins=scratch=frame=0;
                pending=enabled=0;
                suspended=false;
            }
        }
        if(port!=4) return;
        auto& p=pipes[command&15];
        unsigned index=cursor++;
        if(command<16) {
            if(!index) p.size=data;
            else if(index<=32) {
                p.data[2*index-2]=data;
                p.data[2*index-1]=data>>8;
            }
        }
        if((command>>4)==2) {
            p={};
            p.config=data;
        }
        switch(command) {
        case 0xb2: scratch=data & 8191; break;
        case 0xb6: address=data; break;
        case 0xb8: mode=data; break;
        case 0xba: pins=data; break;
        case 0xc2:
            if(!index) enabled=data;
            else enabled |= uint32_t(data)<<16;
            break;
        }
    }

    neo_usb::reply Packet(Byte op, Byte addr, Byte ep, Byte flags, const Byte* out, Byte* in, Word n) {
        if(op==1 || op==2) {
            power=op==1;
            clocked=power && (flags&1);
            suspended=false;
            pending &= ~0x84u;
            return {ack};
        }
        if(op==16 && in) {
            Byte status[]={power,Connected(),active,Byte(pipes[0].config!=0),address,Interrupt(),suspended,0};
            std::copy_n(status,8,in);
            return {ack,8};
        }
        if(!Connected()) return {timeout};
        if(op==3) {
            pipes={};
            active=0;
            address=128;
            suspended=false;
            frame=0;
            pending=1;
            return {ack};
        }
        if(op==4) {
            frame=(addr | (ep<<8)) & 0x7ff;
            pending |= 0x10;
            return {ack};
        }
        if(op==5) {
            suspended=true;
            pending |= 0x84;
            return {ack};
        }
        if(op==6) {
            suspended=false;
            pending = (pending & ~0x84u) | 2;
            return {ack};
        }
        if(op==0x11) {
            clocked=flags&1;
            return {ack};
        }
        if(op<7 || op>9 || ep>14) return {pid_error};
        if(suspended || active!=addr || !(address&128)) return {timeout};
        unsigned index=ep ? ep+1 : unsigned(op==9);
        auto& p=pipes[index];
        if(!(p.config&128)) return {nak};
        if(op==7) {
            if(ep || n!=8 || !out) return {pid_error};
            pipes[1].full=pipes[1].halt=p.halt=p.full=false;
            pipes[0].toggle=pipes[1].toggle=true;
        }
        if(p.halt) return {stall};
        // DUSB defaults to the expected toggle. An explicit duplicate OUT
        // is acknowledged without refilling the FIFO or raising its IRQ.
        if(op!=7 && (flags&8) && p.toggle!=bool(flags&1))
            return op==9 ? neo_usb::reply{toggle_mismatch} : neo_usb::reply{ack,n};
        if(op==9) {
            if(!p.full || !in) return {nak};
            if(p.size>n) return {data_overrun,p.size};
            n=p.size;
            std::copy_n(p.data.begin(),n,in);
            p.full=false;
            if(!ep && !n) active=address&127;
        } else {
            if(p.full) return {nak};
            if(n>p.data.size()) return {data_overrun,n};
            if(n && !out) return {pid_error};
            p.full=true;
            p.setup=op==7;
            p.size=n;
            if(n) std::copy_n(out,n,p.data.begin());
        }
        if(op!=7) p.toggle=!p.toggle;
        pending |= 0x100u<<index;
        return {ack,n};
    }
};
}
