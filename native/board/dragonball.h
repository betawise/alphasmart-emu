// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <bit>
#include <cstdint>

namespace standalone {
// Shared EZ/VZ peripherals. Addresses below are byte offsets in the final
// 4 KiB. The core supplies elapsed cycles, including time spent in STOP.
class DragonBall {
    using Word = uint16_t;
    using Bits = uint32_t;
    static constexpr unsigned Pll = 0x200, Synth = 0x202, Power = 0x206;
    static constexpr unsigned Vector = 0x300, Trigger = 0x302, Mask = 0x304;
    static constexpr unsigned Service = 0x30c, Pending = 0x310, Priority = 0x314;
    static constexpr unsigned Time = 0xb00, Alarm = 0xb04, Watch = 0xb0a;
    static constexpr unsigned Clock = 0xb0c, Events = 0xb0e, Enable = 0xb10;
    static constexpr unsigned Minutes = 0xb12, Day = 0xb1a, AlarmDay = 0xb1c;

    std::array<Word, 2048> words{};
    Word& At(unsigned offset) { return words[offset/2]; }
    Word At(unsigned offset) const { return words[offset/2]; }
    unsigned divider = 0, secondsPhase = 0;
    bool expired = false, counting = false;
    Bits requests = 0;
    unsigned frequency = 0;

    void Reclock() {
        const unsigned dividerCode = (At(Pll) >> 8) & 7;
        unsigned shift = std::popcount(At(Pll) & 0xa0u);
        if(dividerCode < 4) shift += 1 + dividerCode;
        unsigned p = At(Synth) & 255, q = (At(Synth) >> 8) & 15;
        frequency = ((15 + 14*p + q) * 65536u) >> shift;
    }

    void SignalClock() {
        unsigned flags = At(Events) & At(Enable);
        set_pending(1u << 22, flags >> 8);
        set_pending(16, flags & 63);
        set_pending(8, (At(Watch) & 0x82) == 0x82);
    }

    void Second() {
        auto& wd = At(Watch);
        if(wd & 1) {
            wd = (wd & ~0x300) | (((wd >> 8) + 1) & 1) << 8;
            if(!(wd & 0x100)) {
                if(wd & 2) wd |= 0x80;
                else expired = true;
            }
        }
        if(!(At(Clock) & 128)) return;

        auto& flags = At(Events);
        flags |= 16;
        // RTC stores HH:MM in one word and seconds in the next.
        if(++At(Time+2) >= 60) {
            At(Time+2) = 0;
            flags |= 2;
            if(counting) {
                At(Minutes) = (At(Minutes) - 1) & 63;
                counting = At(Minutes) != 63;
            }
            if(At(Minutes) == 63) flags |= 1;
            if((++At(Time) & 255) >= 60) {
                flags |= 32;
                At(Time) = (At(Time) & 0xff00) + 256;
                if(At(Time) >= 0x1800) {
                    At(Time) = 0;
                    At(Day) = (At(Day)+1) % 512;
                    flags |= 8;
                }
            }
        }
        if(At(Time) == At(Alarm) && At(Time+2) == At(Alarm+2) &&
           At(Day) == At(AlarmDay)) flags |= 4;
    }

    struct Timer {
        Word ctl = 0, prer = 0, cmp = 65535, cnt = 0, status = 0, observed = 0;
    };
    Timer timers[2];
    void SignalTimer(unsigned i) {
        set_pending(i ? 32 : 2, timers[i].status && (timers[i].ctl & 16));
    }

public:
    DragonBall() {
        words.fill(0xffff);
        for(auto address : {Trigger, Vector, Time, Time+2, Alarm, Alarm+2,
                            Watch, Events, Enable, Minutes, Day, AlarmDay})
            At(address) = 0;
        At(Mask) = 255;
        At(Priority) = 0x6533;
        At(Power) = 31;
        At(Pll) = 0x24b3;
        At(Synth) = 0x347;
        At(Clock) = 128;
        Reclock();
    }

    unsigned sysclk_hz() const { return frequency; }
    Timer& timer_state(unsigned i) { return timers[i]; }
    const Timer& timer_state(unsigned i) const { return timers[i]; }
    unsigned timer_source_hz(unsigned i) const {
        unsigned source = (timers[i].ctl >> 1) & 7;
        if(source >= 4) return 32768;
        if(source == 1) return frequency;
        return source == 2 ? frequency / 16 : 0;
    }
    void compare(unsigned i) {
        auto& t = timers[i];
        if(!(t.ctl & 256)) t.cnt = 0;
        t.status |= 1;
        SignalTimer(i);
    }
    void advance_clk32() {
        At(Synth) ^= 32768;
        if(!(At(Clock) & 128) && !(At(Watch) & 1)) return;
        // Eight taps from 512 Hz down to 4 Hz. No interrupt state
        // changes between taps unless the calendar divider expires.
        ++divider;
        bool tick = ++secondsPhase >= ((At(Clock) & 32) ? 38400u : 32768u);
        if(!(divider & 63)) {
            unsigned taps = std::min(8, std::countr_zero(divider)-5);
            At(Events) |= (0xffffu << (16-taps)) & 0xff00;
        } else if(!tick) return;
        if(tick) {
            secondsPhase = 0;
            Second();
        }
        SignalClock();
    }
    bool watchdog_trip() const { return expired; }

    void set_pending(Bits mask, bool high) {
        if(high) requests |= mask;
        else requests &= ~mask;
    }
    Bits pending() const { return requests; }
    Bits active() const { return requests & ~((Bits(At(Mask)) << 16) | At(Mask+2)); }
    unsigned irq_vector(unsigned level) const { return (At(Vector) >> 8) | level; }
    bool irq_at_level(unsigned level) const {
        // Sources 5, 12 and 21 route through ILCR instead of fixed pins.
        constexpr unsigned routes[32] = {4,6,4,4,4,0,4,6,4,4,4,4,0,0,0,0,1,2,3,6,5,0,4,0};
        for(Bits bits = active(); bits; bits &= bits-1) {
            unsigned bit = std::countr_zero(bits);
            unsigned priority = routes[bit];
            if(bit == 5 || bit == 12 || bit == 21) {
                unsigned shift = bit == 5 ? 0 : bit == 12 ? 8 : 12;
                priority = (At(Priority) >> shift) & 7;
            }
            if(priority && priority == level) return true;
        }
        return false;
    }

    Word Read(unsigned offset) {
        unsigned a = offset & 0xffe;
        if((a & ~2u) == Service || (a & ~2u) == Pending) {
            Bits bits = a < Pending ? active() : requests;
            return a & 2 ? bits : bits >> 16;
        }
        if((a & 0xfe0) == 0x600) {
            auto& t = timers[(a >> 4) & 1];
            if((a & 15) == 10) t.observed |= t.status;
            Word values[] = {t.ctl,t.prer,t.cmp,0,t.cnt,t.status,65535,65535};
            return values[(a & 15)/2];
        }
        return At(a);
    }

    void write_word(unsigned offset, Word value, Word mask) {
        unsigned a = offset & 0xffe;
        auto store = [&](Word& field, Word writable = 65535) {
            field ^= (field ^ value) & mask & writable;
        };
        if((a & 0xfe0) == 0x600) {
            unsigned i = (a >> 4) & 1;
            auto& t = timers[i];
            switch(a & 15) {
            case 0: store(t.ctl); break;
            case 2: store(t.prer); break;
            case 4: store(t.cmp); break;
            case 10:
                t.status &= ~(mask & t.observed);
                t.observed &= ~mask;
                break;
            }
            SignalTimer(i);
            return;
        }
        auto& cell = At(a);
        switch(a) {
        case Pll: store(cell,0x3fbb); Reclock(); break;
        case Synth:
            if(!(cell & 0x4000)) store(cell,0x0fff);
            cell |= value & mask & 0x4000;
            Reclock();
            break;
        case Vector: store(cell,0xf800); break;
        case Power: store(cell,0x9f); break;
        case Priority: store(cell,0x7777); break;
        case Mask: store(cell,255); break;
        case Mask+2: case Trigger: store(cell); break;
        case Service:
            for(unsigned pin=0; pin<4; ++pin)
                if((value & mask & (1<<pin)) && (At(Trigger) & (0x800>>pin)))
                    set_pending(1u << (16+pin), false);
            break;
        case Day: case AlarmDay: store(cell,511); break;
        case Time: case Alarm: store(cell,0x1f3f); break;
        case Time+2: case Alarm+2: store(cell,63); break;
        case Minutes:
            store(cell,63);
            counting = cell && cell < 63;
            break;
        case Watch:
            store(cell,3);
            if(mask & 0x300) cell &= ~0x300;
            cell &= ~(mask & value & 128);
            break;
        case Clock: store(cell,0xa0); break;
        case Enable: store(cell,0xff3f); break;
        case Events: cell &= ~(value & mask); break;
        default: return;
        }
        if(a >= Watch) SignalClock();
    }
};
}
