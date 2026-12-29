// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../media.h"
#include <algorithm>
#include <array>

namespace standalone {
// M29W320EB, x16 bus. The caller owns storage. Command addresses
// decode only the low word address bits, data writes use the full address.
class NeoFlash {
    enum View { Memory, Identification, Geometry } view = Memory;
    enum Action { Collect, Program, ExitBypass } next = Collect;
    unsigned prefix = 0;
    bool bypass = false;
    unsigned errors = 0;

    static uint16_t Query(unsigned index) {
        // CFI basic query, voltages, timeouts, size and erase regions.
        static constexpr uint8_t descriptor[] = {
            'Q','R','Y', 2,0, 64,0, 0,0,0,0,
            0x27,0x36,0xb5,0xc5, 4,0,10,0,4,0,3,0,
            22, 2,0, 0,0, 2, 7,0,32,0, 62,0,0,1
        };
        return index - 16 < sizeof descriptor ? descriptor[index-16] : 0xffff;
    }

    void Reject() {
        ++errors;
        prefix = 0;
    }

public:
    unsigned rejected_commands() const { return errors; }

    uint16_t Read(const Bytes& image, unsigned offset) const {
        if(view == Geometry) {
            unsigned word = offset / 2;
            if(image.size() == 0x200000) {
                // 16 Mbit bottom boot. CFI describes the sector count
                // minus one and the sector length in 256-byte units.
                static constexpr uint8_t geometry[] = {
                    21, 2,0, 0,0, 4, 0,0,64,0, 1,0,32,0,
                    0,0,128,0, 30,0,0,1
                };
                if(word - 0x27 < sizeof geometry) return geometry[word - 0x27];
            }
            return Query(word);
        }
        if(view == Identification) {
            if(offset == 0) return 0x20;
            if(offset == 2) return image.size() == 0x200000 ? 0x2249 : 0x2257;
            return 0xffff;
        }
        return (image[offset] << 8) | image[offset+1];
    }

    void Write(Bytes& image, unsigned offset, uint16_t data, uint16_t lanes = 0xffff) {
        const uint8_t op = lanes == 0xff00 ? data >> 8 : data;
        const unsigned word = (offset >> 1) & 2047;
        const bool first = word == 0x555 && (lanes & 0xff00);
        const bool second = word == 0x2aa && (lanes & 0xff);
        if(next == Program) {
            // Programming can only discharge bits. Even F0 is payload here.
            if(lanes & 0xff00) image[offset] &= data >> 8;
            if(lanes & 255) image[offset+1] &= data;
            next = Collect;
            return;
        }
        if(op == 0xf0 || (next == ExitBypass && !op)) {
            next = Collect;
            view = Memory;
            bypass = false;
            prefix = 0;
            return;
        }
        if(view != Memory || next == ExitBypass) return Reject();
        if(bypass) {
            if(op == 0xa0) next = Program;
            else if(op == 0x90) next = ExitBypass;
            else Reject();
            return;
        }
        if(!prefix && word == 0x55 && op == 0x98) {
            view = Geometry;
            return;
        }
        // Normal and erase commands each start with AA,55. Erase
        // requires this key a second time after the 80 command.
        if(prefix % 3 != 2) {
            bool valid = prefix % 3 ? second && op == 0x55 : first && op == 0xaa;
            if(valid) ++prefix;
            else Reject();
            return;
        }
        bool erase = prefix == 5;
        prefix = 0;
        if(erase && op == 0x30) {
            unsigned bytes = offset < 65536 ? 8192 : 65536;
            if(image.size() == 0x200000 && offset < 65536) {
                bytes = offset < 0x4000 ? 0x4000 : offset < 0x8000 ? 0x2000 : 0x8000;
            }
            std::fill_n(image.begin() + offset / bytes * bytes, bytes, 255);
        } else if(!first) Reject();
        else if(erase) {
            if(op == 0x10) std::fill(image.begin(), image.end(), 255);
            else Reject();
        } else if(op == 0x80) prefix = 3;
        else if(op == 0x90) view = Identification;
        else if(op == 0xa0) next = Program;
        else if(op == 0x20) bypass = true;
        else Reject();
    }
};
}
