// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#ifdef ALPHA_UNICORN
#include <memory>
#endif
#include <span>
#include <cstdint>
#if !defined(ALPHA_MUSASHI) && !defined(ALPHA_UNICORN)
#include "Moira.h"
#endif
#ifdef ALPHA_EXPOSURE
#include "benchmarks/exposure.h"
#endif
#include "media.h"
#include "as3000.h"
#include "neo_usb.h"
#include "keyboard.h"
#include "flash.h"
#include "dragonball.h"
#include "vz-uart.h"
#include "lcd.h"
#include <stdexcept>
namespace standalone {
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;

constexpr u32 Flash = 0x400000;
constexpr u32 Applet = 0x470000;
constexpr u32 Usb = 0x02000000;
constexpr u32 Right = 0x01000000;
constexpr u32 Left = 0x01008000;
constexpr u32 RegisterBase = 0xfffff000;
constexpr u32 Crystal = 32768;
constexpr u32 WordSize = 0x1a0bc;

struct Board {
    Model model = Model::Neo2;
    Bytes ram = Bytes(0x80000);
    As3000 ez;
    bool classic = false;
    Bytes flash = Bytes(4 << 20, 255);
    NeoFlash nor;
    DragonBall vz;
    Keyboard keys;
    NeoUsb usb;
    std::array<VzUart,2> uart{VzUart{}, VzUart{true}};
    static constexpr u32 UartBase = 0xfffff900;
    bool IsUart(u32 address) const {
        unsigned port = address - UartBase;
        return !classic && (port < 12 || (port >= 16 && port < 30));
    }
    void UpdateUartInterrupt(unsigned channel) {
        vz.set_pending(channel ? 0x1000 : 4, uart[channel].Interrupt());
    }
    u16 ReadUart(u32 address, u16 mask) {
        unsigned channel = (address >> 4) & 1;
        u16 result = uart[channel].Read((address & 15)/2, mask);
        UpdateUartInterrupt(channel);
        return result;
    }
    void WriteUart(u32 address, u16 value, u16 mask) {
        unsigned channel = (address >> 4) & 1;
        uart[channel].SetClock(ClockHz());
        uart[channel].Write((address & 15)/2, value, mask);
        UpdateUartInterrupt(channel);
    }
    Lcd lcd[2];
    std::array<u8, 4096> gpio{};
    u8 edges = 0, pins = 0xff;
    uint64_t fraction[2]{};
    u32 crystalPhase = 0, usbPhase = 0;
    uint64_t ticks = 0;

    void Disconnect();
    size_t Packet(std::span<const uint8_t> request, Bytes& response);

    void Load(const Media& media, const Storage* storage = nullptr) {
        if(media.flash.size() != FlashSize(media.model))
            throw std::runtime_error("Wrong flash geometry");
        model = media.model;
        classic = media.model == Model::AS3000;
        ram.resize(classic ? 0x40000 : 0x80000);
        if(storage && (storage->ram.size() != ram.size() || storage->flash.size() != media.flash.size()))
            throw std::runtime_error("Wrong session geometry");
        flash = storage ? storage->flash : media.flash;
        ez.font = media.font;
        if(storage) ram = storage->ram;
        usb = NeoUsb();
        if(model == Model::Neo) usb.legacy.emplace();
        uart = {VzUart{}, VzUart{true}};
        keys.Load(flash, classic);
        if(!classic || !storage) std::copy_n(flash.begin(), classic ? 1024 : 256, ram.begin());
    }

    void UpdateKeys(bool transition) {
        if(classic) {
            vz.set_pending(64, keys.Scan(65535) != 255);
            return;
        }
        const auto* d = gpio.data()+0x418;
        unsigned inputs = ~d[0] & 255;
        unsigned sample = (keys.NeoColumns(gpio) & inputs) | (d[1] & d[0]);
        unsigned asserted = sample ^ d[4];
        if(transition) edges |= (pins ^ sample) & asserted & inputs & 15;
        pins = sample;
        unsigned levels = (asserted & ~d[7]) | (edges & d[7]);
        unsigned interrupts = levels & inputs & d[5];
        vz.set_pending(0xf00, false);
        vz.set_pending(interrupts << 8, true);
        vz.set_pending(64, inputs & d[6] & ~sample);
    }

    void Key(unsigned usage, bool down) {
        keys.Set(usage, down);
        UpdateKeys(true);
    }

    unsigned ClockHz() const {
        return classic ? 16000000 : vz.sysclk_hz();
    }

    bool UsbInterrupt() const {
        return classic ? ez.d11.vbus && !ez.d11.irq_r() : usb.controller_interrupt();
    }

    // Host input changes only between steps. USB packets can already have
    // changed the line since the last Advance, before the next frame tick.
    unsigned IdleCycles() const {
        constexpr unsigned poll = 2; // Moira's stopped 68000 polls IPL every two cycles.
        const unsigned hz = ClockHz();
        if(crystalPhase >= hz || UsbInterrupt() != bool(vz.pending() & 0x100000)) {
            return poll;
        }

        // RTC, watchdog, USB frames and host Run deadlines use crystal ticks.
        unsigned cycles = (hz - crystalPhase + Crystal - 1) / Crystal;
        if(!classic) {
            double deadline = std::min(uart[0].Deadline(), uart[1].Deadline()) * hz;
            if(deadline < cycles) cycles = std::max(1u, unsigned(std::ceil(deadline)));
        }
        if(classic && ez.nor.pending) {
            cycles = std::min(cycles, ez.nor.pending);
        }
        for(unsigned i = 0; i < 2; ++i) {
            const auto& timer = vz.timer_state(i);
            if(!(timer.ctl & 1)) continue;
            const unsigned source = vz.timer_source_hz(i);
            if(!source) continue;
            const uint64_t period = uint64_t(hz) * (timer.prer + 1);
            // A PLL or prescaler write can shorten an in-flight period.
            if(fraction[i] >= period) return poll;
            const uint64_t untilTick = (period - fraction[i] + source - 1) / source;
            if(untilTick < cycles) cycles = unsigned(untilTick);
        }
        // Match the first normal poll ending at or after the event.
        return (cycles + poll - 1) / poll * poll;
    }

    // Integrate peripheral clocks at instruction boundaries. A read of TCN
    // never advances time. Process every compare even for short periods.
    void Advance(unsigned cycles) {
        if(classic) {
            ez.nor.Advance(flash, cycles);
            for(auto& display : ez.lcd) display.Tick(cycles);
        }
        unsigned hz = ClockHz();
        if(!classic) {
            for(unsigned channel = 0; channel < uart.size(); ++channel) {
                if(uart[channel].Deadline() == SerialLine::Never) continue;
                uart[channel].SetClock(hz);
                uart[channel].Advance(double(cycles)/hz);
                UpdateUartInterrupt(channel);
            }
        }
        uint64_t phase = crystalPhase + uint64_t(cycles) * Crystal;
        while(phase >= hz) {
            phase -= hz;
            ++ticks;
            vz.advance_clk32();
            usbPhase += 1000;
            if(usbPhase >= Crystal) {
                usbPhase -= Crystal;
                if(!classic) usb.tick_1ms();
                else if(ez.d11.connected()) ez.d11.frame = (ez.d11.frame + 1) & 2047;
            }
        }
        crystalPhase = phase;
        if(vz.timer_state(0).ctl & 1) AdvanceTimer(0, cycles, hz);
        if(vz.timer_state(1).ctl & 1) AdvanceTimer(1, cycles, hz);
        vz.set_pending(0x100000, UsbInterrupt());
    }

    void ResetAfterWatchdog() {
        Board fresh;
        fresh.model = model;
        fresh.classic = classic;
        fresh.ram = std::move(ram);
        fresh.flash = std::move(flash);
        fresh.ez.font = std::move(ez.font);
        fresh.ticks = ticks;
        fresh.keys = keys;
        fresh.keys.systemScan = false;
        if(model == Model::Neo) fresh.usb.legacy.emplace();
        fresh.usb.printer = std::move(usb.printer);
        fresh.usb.printer.ResetBus();
        fresh.uart = std::move(uart);
        for(auto& channel : fresh.uart) channel.Restart();
        if(!classic) std::copy_n(fresh.flash.begin(), 256, fresh.ram.begin());
        *this = std::move(fresh);
        UpdateKeys(false);
    }

    void AdvanceTimer(unsigned i, unsigned cycles, unsigned hz) {
        auto& timer = vz.timer_state(i);
        uint64_t phase = fraction[i] + uint64_t(cycles) * vz.timer_source_hz(i);
        uint64_t period = uint64_t(hz) * (timer.prer + 1);
        while(phase >= period) {
            phase -= period;
            if(++timer.cnt == timer.cmp) {
                vz.compare(i);
            }
        }
        fraction[i] = phase;
    }

    static bool Port(unsigned p) {
        return (p >= 0x400 && p < 0x500);
    }

    u8 ReadRegister(u16 address) {
        unsigned p = address & 4095;
        if(classic && (Port(p) || p < 512)) return ez.Input(p, gpio, keys);
        if(!Port(p)) {
            u16 pair = vz.Read(p);
            return p % 2 ? pair : pair >> 8;
        }
        // Cable power is sampled at PB1, cable type at PF7.
        switch(p) {
        case 0x409: {
            unsigned sense = usb.vbus() ? 255 : 253;
            if(usb.legacy && usb.legacy->Interrupt()) sense &= ~64;
            return sense ^ ((sense ^ gpio[p]) & gpio[p-1]);
        }
        case 0x419: UpdateKeys(false); return pins;
        case 0x429: return usb.vbus() ? 127 : 255;
        case 0x449: return (gpio[p] | 32) & (usb.legacy && usb.vbus() ? 253 : 255);
        case 0x408: case 0x410: case 0x411: case 0x440: return gpio[p];
        default: return p >= 0x418 && p <= 0x41f ? gpio[p] : 255;
        }
    }

    void WriteRegister(u16 address, u8 value) {
        unsigned p = address & 4095;
        if(classic && (Port(p) || p < 512)) {
            gpio[p] = value;
            ez.Output(p, gpio);
            return;
        }
        if(!Port(p)) {
            unsigned shift = p % 2 ? 0 : 8;
            vz.write_word(p, value << shift, 255 << shift);
            return;
        }
        if(p == 0x410 || p == 0x408 || p == 0x440) keys.systemScan = true;
        switch(p) {
        case 0x419: edges &= ~(gpio[0x41f] & value); break;
        case 0x41b: value &= 0xf0; break;
        case 0x41c: case 0x41d: case 0x41f: value &= 15; break;
        }
        gpio[p] = value;
        UpdateKeys(false);
    }
};

// Select the CPU at build time. Keep the board and bus in the machine
// itself so that the hot Moira callbacks retain their original layout.
#if defined(ALPHA_UNICORN)
struct Machine {
    struct Engine;
    Machine();
    ~Machine();
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;
    void Start();
    void RunUntil(uint64_t end);
    bool isStopped();
#elif defined(ALPHA_MUSASHI)
struct Machine {
    Machine();
    ~Machine();
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;
    void Start();
    bool isStopped();

private:
    void Activate();
    void Execute(int level);
    void* context;

public:
#else
using moira::IrqMode;
using moira::Moira;
struct Machine : Moira {
    void Start() {
        setModel(moira::CPUModel::M68000);
        reset();
    }
#endif
    // Const bus callbacks can still advance a device's read latch.
    mutable Board board;
#ifdef ALPHA_UNICORN
private:
    friend struct Instrumented;
    std::unique_ptr<Engine> engine;
public:
#else
    void RunUntil(uint64_t end) {
        while(board.ticks < end) Step();
    }
#endif

    // Both buses are big endian. Only the Neo has word-wide NOR and
    // ISP1763 register ports. Never split a FIFO operation into two reads.
    template<bool Wide>
    u16 Fetch(u32 address) const {
        auto& b = board;
        if(address < b.ram.size() - unsigned(Wide)) {
            if constexpr(Wide) return (b.ram[address] << 8) | b.ram[address+1];
            return b.ram[address];
        }
        u32 offset = address - Flash;
        // Keep instruction fetches on the array path. Both x8 chip reads
        // still see the current flash mode, including status and ID commands.
        if(offset < b.flash.size() - unsigned(Wide)) {
            if(b.classic) {
                unsigned high = b.ez.nor.Read(b.flash, offset);
                if constexpr(Wide) return high * 256 + b.ez.nor.Read(b.flash, offset+1);
                return high;
            }
            auto data = b.nor.Read(b.flash, offset & ~1u);
            return Wide || (offset & 1) ? data : data >> 8;
        }
        return FetchDevice<Wide>(address);
    }

    template<bool Wide>
    u16 FetchDevice(u32 address) const {
        auto& b = board;
        if(!b.classic && address - Usb < 256) return b.usb.read(address & 254);
        if(b.IsUart(address)) {
            if constexpr(Wide) return b.ReadUart(address, 0xffff);
            return address & 1 ? b.ReadUart(address, 0x00ff) : b.ReadUart(address, 0xff00) >> 8;
        }
        if constexpr(Wide) {
            unsigned high = Fetch<false>(address);
            return high*256 + (Fetch<false>(address+1) & 255);
        }
        if(address >= RegisterBase) return b.ReadRegister(address);
        if(b.classic) {
            if(address == 0x600000) return b.ez.matrixHigh;
        } else {
            if(address - Left < 2) return b.lcd[0].Read(address & 1);
            if(address - Right < 2) return b.lcd[1].Read(address & 1);
        }
        return 255;
    }

    template<bool Wide>
    void Store(u32 address, u16 value) const {
        auto& b = board;
        if(address < b.ram.size() - unsigned(Wide)) {
            if constexpr(Wide) b.ram[address++] = value >> 8;
            b.ram[address] = value;
            return;
        }
        u32 offset = address - Flash;
        if(b.IsUart(address)) {
            unsigned shift = !Wide && !(address & 1) ? 8 : 0;
            b.WriteUart(address, value << shift, Wide ? 65535 : 255 << shift);
            return;
        }
        if(!b.classic) {
            if(offset < b.flash.size() - unsigned(Wide)) {
                unsigned shift = !Wide && !(offset & 1) ? 8 : 0;
                b.nor.Write(b.flash, offset & ~1u, value << shift, Wide ? 65535 : 255 << shift);
                return;
            }
            if(address - Usb < 256) {
                b.usb.write(address & 254, value, Wide ? 65535 : 255);
                return;
            }
        }
        if constexpr(Wide) {
            Store<false>(address, value >> 8);
            Store<false>(address+1, value & 255);
        } else if(address >= RegisterBase) {
            b.WriteRegister(address,value);
        } else if(b.classic) {
            if(address == 0x600000) b.ez.matrixHigh = value;
            if(offset < b.flash.size() - unsigned(Wide) && !(b.gpio[0x110] & 128))
                b.ez.nor.Write(offset, value);
        } else {
            if(address - Left < 2) b.lcd[0].Write(address & 1,value);
            if(address - Right < 2) b.lcd[1].Write(address & 1,value);
        }
    }

#if !defined(ALPHA_MUSASHI) && !defined(ALPHA_UNICORN)
    void CheckBusTimeout(u32 address) const {
        if(!board.classic || address - 0x30000000u >= 0x10000 ||
           !(board.ez.systemControl & As3000::BusTimeoutEnable)) return;
        board.ez.systemControl |= As3000::BusTimeout;
        const_cast<Machine*>(this)->setClock(getClock() + 128);
        throw moira::BusError(address);
    }
    u8 read8(u32 address) const override {
        CheckBusTimeout(address);
        return Fetch<false>(address);
    }
    u16 read16(u32 address) const override {
        CheckBusTimeout(address);
        return Fetch<true>(address);
    }
    u32 read32(u32 address) const override {
        u32 high = read16(address);
        return (high << 16) | read16(address+2);
    }
    void write8(u32 address, u8 value) const override {
        CheckBusTimeout(address);
        Store<false>(address,value);
    }
    void write16(u32 address, u16 value) const override {
        CheckBusTimeout(address);
        Store<true>(address,value);
    }
    void write32(u32 address, u32 value) const override {
        write16(address,value >> 16);
        write16(address+2,value);
    }

    IrqMode readIrqVector(u8 level, u8* vector) const override {
        *vector = board.vz.irq_vector(level);
        return IrqMode::USER;
    }

#endif

#ifndef ALPHA_UNICORN
    void Step() {
        if(board.vz.watchdog_trip()) {
            board.ResetAfterWatchdog();
            Start();
            return;
        }
        int level = board.vz.active() ? 6 : 0;
        while(level && !board.vz.irq_at_level(level)) {
            --level;
        }
#ifdef ALPHA_MUSASHI
        Execute(level);
#else
        if(getIPL() != level) {
            setIPL(level);
        }
        // A sampled IPL can still wake the CPU after the line drops. Leave
        // IRQ checks, trace exceptions and debugger work to Moira.
        if(flags == moira::State::STOPPED && !level && !reg.ipl) {
            const unsigned cycles = board.IdleCycles();
            setClock(getClock() + cycles);
            board.Advance(cycles);
            return;
        }
#ifdef ALPHA_EXPOSURE
        if(!(flags & moira::State::STOPPED)) exposure.Sample(*this, Flash);
#endif
        const auto cycles = execute();
        if(isHalted()) {
            throw std::runtime_error("halt");
        }
        board.Advance(cycles);
#endif
    }
#endif
};

} // namespace standalone
