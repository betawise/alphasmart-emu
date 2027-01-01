// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "machine.h"
#include <algorithm>
#include <exception>
#include <functional>
#include <optional>
#include <utility>
#include <string_view>

namespace standalone {

// Script-independent probes. No scripting library or host transport is
// required. Bus taps run during an instruction, stops occur after it.
struct Instrumented : Machine {
    struct Range {
        u32 first, last;

        bool Covers(u32 address, u16 mask) const {
            if(mask == 0xff) ++address;
            return address <= last && address + (mask == 0xffff) >= first;
        }
    };

    struct Access {
        bool write;
        u32 address;
        u16 data, mask;
    };

    bool exited = false;
    mutable bool inTap = false, writeTap = false;
    std::optional<u32> nextPC;
    mutable std::exception_ptr callbackError;
    std::optional<Range> stack;
    mutable u32 lowestSP = UINT32_MAX;
    std::optional<Range> watch;
    bool watchWrites = false;
    mutable std::optional<Access> hit;
    std::array<std::array<bool, 65536>, 2> watched{};

#ifdef ALPHA_UNICORN
    void Start();
    void Restart() { Start(); }
    u32 ProgramCounter() const;
    u32 getSP() const;
    void OnExecute(u32 pc, std::function<void()> callback);
    void AddProbe(bool write, u32 first, u32 last);
    void Invalidate(u32 address, int width);
    void Resume(u32 pc);
    u32 Register(std::string_view name, std::optional<u32> value = {});
    void Run(uint64_t deadline, std::span<const u32> stops, void (*poll)(Board&));
#else
    void Restart() {
        setIPL(0);
        reset();
    }
    u32 ProgramCounter() const { return getPC(); }
#endif

    void BeginStack(u32 first, u32 last) {
        if(first > last) throw std::invalid_argument("invalid stack range");
#ifdef ALPHA_UNICORN
        AddProbe(true, first, last);
#endif
        stack = Range{first, last};
        lowestSP = getSP();
    }

    void Watch(bool write, u32 first, u32 last) {
        if(first > last) throw std::invalid_argument("invalid watch range");
        watch = Range{first, last};
        watchWrites = write;
        hit.reset();
    }

    void MarkTap(bool write, u32 first, u32 last) {
        if(first > last) throw std::invalid_argument("invalid tap range");
#ifdef ALPHA_UNICORN
        AddProbe(write, first, last);
#endif
        for(u32 page = first >> 8; page <= last >> 8; ++page)
            watched[write][page & 65535] = true;
    }

    virtual u16 Dispatch(bool, u32, u16 data, u16) const { return data; }

    u16 Notify(bool write, u32 address, u16 data, u16 mask) const {
        if(write && stack && stack->Covers(address, mask)) {
            // MOVEM can publish the write before updating A7. Count the
            // first in-range byte as well as SP, including the low lane.
            const u32 destination = std::max(stack->first, address + (mask == 0xff));
            lowestSP = std::min(lowestSP, std::min(getSP(), destination));
        }
        if(watched[write][(address >> 8) & 65535] && !callbackError) {
            inTap = true;
            writeTap = write;
            try {
                data = Dispatch(write, address, data, mask);
            } catch(...) {
                // Moira handles CPU faults inside execute(). Rethrow script
                // failures outside that handler so the binding keeps its traceback.
                callbackError = std::current_exception();
            }
            inTap = false;
        }
        // Preserve the first matching bus cycle of a multi-access instruction.
        if(watch && write == watchWrites && !hit && watch->Covers(address, mask))
            hit = Access{write, address, data, mask};
        return data;
    }

#ifndef ALPHA_UNICORN
    u16 read16(u32 address) const override {
        return Notify(false, address, Machine::read16(address), 0xffff);
    }

    u8 read8(u32 address) const override {
        auto data = Notify(false, address & ~1u, Machine::read8(address) * 257,
                           address % 2 ? 0xff : 0xff00);
        return address % 2 ? data : data >> 8;
    }

    void write16(u32 address, u16 value) const override {
        Machine::write16(address, Notify(true, address, value, 0xffff));
    }

    void write8(u32 address, u8 value) const override {
        auto data = Notify(true, address & ~1u, value * 257, address % 2 ? 0xff : 0xff00);
        Machine::write8(address, address % 2 ? data : data >> 8);
    }

    void Resume(u32 pc) {
        flags &= ~moira::State::STOPPED;
        jump(pc);
    }

#endif

    // Direct test accesses bypass taps. Device reads may still have side effects.
    u32 Memory(u32 address, int width, std::optional<u32> value = {}) {
        if(width != 8 && width != 16 && width != 32)
            throw std::invalid_argument("invalid memory width");
        if(value) {
            if(width == 8) Store<false>(address, *value);
            else {
                if(width == 32) Store<true>(address, *value >> 16);
                Store<true>(address + (width == 32 ? 2 : 0), *value);
            }
#ifdef ALPHA_UNICORN
            Invalidate(address, width);
#endif
            return *value;
        }
        if(width == 8) return u8(Fetch<false>(address));
        u32 high = Fetch<true>(address);
        return width == 32 ? (high << 16) | Fetch<true>(address + 2) : high;
    }

#ifndef ALPHA_UNICORN
    u32 Register(std::string_view name, std::optional<u32> value = {}) {
        if(name == "PC" || name == "CURPC") {
            if(value) {
                // A bus callback must not replace its own instruction queue.
                if(inTap) nextPC = *value;
                else Resume(*value);
            }
            if(inTap && writeTap) return getPC0();
            return getPC() + (name == "PC" && isStopped() ? 2 : 0);
        }
        if(name == "SR") {
            if(value) setSR(*value);
            return getSR();
        }
        if(name == "SP") {
            if(value) setSP(*value);
            return getSP();
        }
        if(name.size() == 2 && name[1] >= '0' && name[1] <= '7') {
            int index = name[1] - '0';
            if(name[0] == 'D') {
                if(value) setD(index, *value);
                return getD(index);
            }
            if(name[0] == 'A') {
                if(value) setA(index, *value);
                return getA(index);
            }
        }
        throw std::invalid_argument("unknown register");
    }

    template<class Poll>
    void Run(uint64_t deadline, std::span<const u32> stops, Poll poll) {
        if(inTap) throw std::logic_error("recursive execution in bus tap");
        hit.reset();
        if(stops.empty() && !watch) Advance<false>(deadline, stops, poll);
        else Advance<true>(deadline, stops, poll);
    }

private:
    template<bool check, class Poll>
    void Advance(uint64_t deadline, std::span<const u32> stops, Poll poll) {
        while(!exited && board.ticks < deadline) {
            if constexpr(check) {
                if(hit || std::find(stops.begin(), stops.end(), getPC()) != stops.end()) break;
            }
            poll(board);
            Step();
            if(callbackError) std::rethrow_exception(std::exchange(callbackError, {}));
            if(nextPC) {
                Resume(*nextPC);
                nextPC.reset();
            }
        }
    }
#endif
};
}
