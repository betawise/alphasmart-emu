// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../media.h"
#include <array>
#include <bit>

namespace standalone {
// Decode the selected firmware's scan-code and HID tables at boot.
struct Keyboard {
    std::array<uint8_t,257> switchFor{};
    std::array<uint8_t,16> rows{};
    bool systemScan = false;

    Keyboard() {
        rows.fill(255);
        switchFor.fill(255);
    }
    void Load(const Bytes& flash, bool classic) {
        switchFor.fill(255);
        unsigned matrix = classic ? 0xea49c : 0x4c37b;
        unsigned codes = classic ? 0xea04a : 0x4c32a;
        unsigned stride = 1;
        if(!classic) {
            switch(IdentifyNeoSystem(flash)) {
            case NeoSystem::V32: matrix = 0x1f0ea2; codes = 0x1f0a50; break;
            case NeoSystem::V34: matrix = 0x451b9; codes = 0x45168; break;
            case NeoSystem::V37: matrix = 0x48405; codes = 0x483b4; break;
            case NeoSystem::V38SC: matrix = 0x4c69a; codes = 0x4c5aa; stride = 3; break;
            case NeoSystem::V315: break;
            case NeoSystem::Unknown: return;
            }
        }
        for(unsigned contact = 0; contact < 128; ++contact) {
            unsigned id = flash.at(matrix + contact);
            if(id >= 81) continue;
            unsigned usage = flash.at(codes + id*stride);
            if(!classic && id == 42) usage = 256; // Send
            if(usage && usage != 255) switchFor[usage] = contact;
        }
    }
    void Set(unsigned usage, bool down) {
        if(usage >= switchFor.size()) return;
        unsigned location = switchFor[usage];
        if(location == 255) return;
        auto& row = rows[location % 16];
        unsigned mask = 1 << (location/16);
        if(down) row &= ~mask;
        else row |= mask;
    }
    uint8_t Scan(unsigned selected) const {
        unsigned result = 255;
        while(selected) {
            result &= rows[std::countr_zero(selected)];
            selected &= selected-1;
        }
        return result;
    }
    uint8_t NeoColumns(const auto& ports) const {
        if(!systemScan) return rows[ports[0x411] & 15];
        // PC7..0 drive rows 0..7, PB5 row 9, PK7..2 rows 10..15.
        unsigned inputs = ports[0x408] & 32 ? 512 : 0;
        for(unsigned bit = 0; bit < 8; ++bit) {
            unsigned pin = 128 >> bit;
            if(ports[0x410] & pin) inputs |= 1 << bit;
            if(bit < 6 && (ports[0x440] & pin)) inputs |= 1024 << bit;
        }
        return Scan(inputs);
    }
};
}
