// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "alphasmart_usb.h"
#include "media.h"
#include <vector>
#include <bit>

namespace standalone {
// MT28F008B3B command set, block boundaries and nominal timings follow
// the AlphaSmart MAME intelfsh.cpp model with WP# high. The board uses
// an 8-bit bus, so a word write issues two consecutive chip writes.
struct BootFlash {
    enum class Mode { Array, Identifier, Status, Program, Erase };
    Mode mode = Mode::Array;
    uint8_t status = 0x80, data = 0;
    unsigned pending = 0, address = 0, length = 0;

    uint8_t Read(const Bytes& flash, unsigned offset) const {
        if(mode == Mode::Identifier) return offset & 1 ? 0x99 : 0x89;
        if(mode == Mode::Status) return status;
        return flash[offset];
    }

    void Write(unsigned offset, uint8_t value) {
        if(pending) return;
        if(mode == Mode::Program || mode == Mode::Erase) {
            bool erase = mode == Mode::Erase;
            mode = Mode::Status;
            if(erase && value != 0xd0) {
                status |= 0x30;
                return;
            }
            status &= ~0x80;
            if(!erase) {
                address = offset;
                data = value;
                length = 0;
                pending = 192; // 12 us at 16 MHz
                return;
            }
            pending = offset < 0x8000 ? 8000000 : 44800000;
            if(offset < 0x4000) {
                address = 0;
                length = 0x4000;
            } else if(offset < 0x8000) {
                address = offset & 0x6000;
                length = 0x2000;
            } else if(offset < 0x20000) {
                address = 0x8000;
                length = 0x18000;
            } else {
                address = offset & 0xe0000;
                length = 0x20000;
            }
            return;
        }
        switch(value) {
        case 0xff: mode = Mode::Array; break;
        case 0x90: mode = Mode::Identifier; break;
        case 0x50: status &= ~0x38; [[fallthrough]];
        case 0x70: mode = Mode::Status; break;
        case 0x10: case 0x40: mode = Mode::Program; break;
        case 0x20: mode = Mode::Erase; break;
        }
    }

    void Advance(Bytes& flash, unsigned cycles) {
        if(!pending) return;
        pending -= std::min(pending, cycles);
        if(pending) return;
        if(length) std::fill_n(flash.begin()+address, length, 255);
        else flash[address] &= data;
        status |= 0x80;
    }
};

struct CharacterLcd {
    std::array<uint8_t, 128> text;
    std::array<uint8_t, 64> custom{};
    bool enabled = false, cursor = false, blink = false, graphics = false;
    bool four = false, second = false, increment = true;
    uint8_t shift = 0, address = 0, high = 0, input = 0;
    unsigned busy = 0;
    static constexpr unsigned CpuHz = 16000000, LcdHz = 270000;
    CharacterLcd() { text.fill(' '); }

    void SetBusy(unsigned clocks) { busy = (clocks*CpuHz + LcdHz-1)/LcdHz; }
    void Tick(unsigned cycles) { busy -= std::min(busy, cycles); }
    void Advance() {
        address = (address + (increment ? 1 : -1)) & (graphics ? 63 : 127);
    }

    // Each controller is wired to the same four data lines on Port C.
    uint8_t Strobe(uint8_t port) {
        bool data = port & 32;
        bool read = port & 16;
        bool low = second;
        second = four && !second;
        if(read) {
            if(!low) {
                input = data ? (graphics ? custom[address] : text[address]) : (address | (busy ? 128 : 0));
            }
            if(data && !second) Advance();
            return low ? input & 15 : input >> 4;
        }
        if(!low) high = port << 4;
        if(second) return 0;
        uint8_t value = high | (low ? port & 15 : 0);
        SetBusy(!data && (value == 1 || value == 2 || value == 3) ? 410 : 10);
        if(data) {
            if(graphics) custom[address] = value;
            else text[address] = value;
            Advance();
        } else if(value & 0xc0) {
            graphics = !(value & 128);
            address = value & (graphics ? 63 : 127);
        } else if(value & 32) {
            four = !(value & 16);
        } else if(value & 16) {
            if(value & 8) shift = (shift + (value & 4 ? 39 : 1)) % 40;
            else address = (address + (value & 4 ? 1 : -1)) & (graphics ? 63 : 127);
        } else if(value & 8) {
            enabled = value & 4;
            cursor = value & 2;
            blink = value & 1;
        } else if(value & 4) {
            increment = value & 2;
        } else if(value) {
            if(value == 1) text.fill(' ');
            shift = address = 0;
            graphics = false;
        }
        return 0;
    }
};

struct As3000 {
    BootFlash nor;
    CharacterLcd lcd[2];
    alphasmart_usb_chip d11;
    std::vector<uint8_t> font;
    uint8_t matrixHigh = 0, lcdInput = 0;
    uint8_t systemControl = 0x0c;
    static constexpr uint8_t BusTimeoutEnable = 0x10, BusTimeout = 0x80;
    void WriteSystemControl(uint8_t data) {
        systemControl = (systemControl & 0xe0 & ~data) | (data & 0x1d);
    }
    // PA0..6 select rows 1..7. The external latch at 600000
    // selects rows 9..15 and row zero. All selects are active low.
    uint8_t Input(unsigned port, const auto& latch, const auto& keyboard) const {
        if(!port) return systemControl;
        if(port >= 4 && port < 8) return 1;
        if(port == 0x419) {
            unsigned lines = (matrixHigh << 8) | (latch[0x401] & 127);
            return keyboard.Scan(std::rotl(uint16_t(~lines),1));
        }
        if(port == 0x429) return d11.vbus && d11.irq_r() ? 2 : 0;
        if(port == 0x431) return 16;
        if(port != 0x411 && port != 0x421) return latch[port];
        unsigned external = lcdInput;
        unsigned direction = latch[port-1];
        if(port == 0x421) {
            external = d11.vbus ? (d11.sda_r()*2 + d11.scl_r()*4) : 1;
            // On the selected open-drain lines even an output-high reads
            // the actual pin, including the D11's ACK pulling SDA low.
            direction &= ~(latch[0x423] & 6);
        }
        return external ^ ((external ^ latch[port]) & direction);
    }

    void Output(unsigned port, auto& latch) {
        if(!port) WriteSystemControl(latch[port]);
        if(port == 0x411) {
            auto bus = latch[port];
            if(bus & 64) lcdInput = lcd[0].Strobe(bus);
            if(bus & 128) lcdInput = lcd[1].Strobe(bus);
        }
        if(port >= 0x420 && port <= 0x423) {
            // Open-drain I2C lines float high unless actively pulled low.
            unsigned low = latch[0x420] & latch[0x423] & ~latch[0x421];
            d11.lines(!(low & 4), !(low & 2));
        }
    }
};
}
