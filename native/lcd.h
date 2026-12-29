// SPDX-License-Identifier: GPL-3.0-or-later
// Parallel bus subset adapted from Kirk Meyer's MAME st7565.cpp.
#pragma once
#include <array>
#include <cstdint>

struct Lcd {
    using Byte = std::uint8_t;
    static constexpr unsigned Columns = 132;
    std::array<Byte, 9 * Columns> ram{};
    Byte page = 0, column = 0, saved = 0, latch = 0, start = 0;
    bool on = false, adc = false, flip = false, reverse = false, all = false;
    bool parameter = false, modify = false, dummy = true;
    unsigned writes = 0;

    bool Pixel(int x, int y) const {
        int col = adc ? 131 - x : x;
        int line = y == 64 ? 64 : ((flip ? 63-y : y) + start) & 63;
        bool bit = (ram[line/8*132 + col] >> (line % 8)) & 1;
        return on && (all || bit != reverse);
    }

    void Advance() {
        if(column < Columns - 1) {
            ++column;
        }
    }

    Byte Read(bool data) {
        if(!data) {
            return (adc ? 0x40 : 0) | (on ? 0 : 0x20);
        }
        Byte result = latch;
        if(page < 9 && column < Columns) {
            if(!dummy && !modify) {
                Advance();
            }
            latch = ram[page * Columns + column];
        } else {
            latch = 0xff;
        }
        dummy = false;
        return result;
    }

    void Write(bool data, Byte value) {
        if(data) {
            ++writes;
            dummy = true;
            latch = value;
            if(page < 9 && column < Columns) {
                ram[page * Columns + column] = page == 8 ? value & 1 : value;
                Advance();
            }
        } else if(parameter) {
            parameter = false;
        } else if(value == 0x81 || value == 0xf8 || value == 0xad) {
            parameter = true;
        } else if((value & 0xfe) == 0xae) {
            on = value & 1;
        } else if((value & 0xc0) == 0x40) {
            start = value & 63;
        } else if((value & 0xf0) == 0xb0) {
            page = value & 15;
            dummy = true;
        } else if(value < 32 && !modify) {
            column = value < 16 ? (column & 0xf0) | value : (column & 15) | (value << 4);
            dummy = true;
        } else if((value & 0xfe) == 0xa0) {
            adc = value & 1;
        } else if((value & 0xfe) == 0xa4) {
            all = value & 1;
        } else if((value & 0xfe) == 0xa6) {
            reverse = value & 1;
        } else if((value & 0xf0) == 0xc0) {
            flip = value & 8;
        } else if(value == 0xe0) {
            saved = column;
            modify = true;
        } else if(value == 0xee) {
            column = saved;
            modify = false;
            dummy = true;
        } else if(value == 0xe2) {
            page = column = saved = start = 0;
            modify = flip = false;
            dummy = true;
        }
    }
};
