// SPDX-License-Identifier: GPL-3.0-or-later
#include "media.h"
#include <algorithm>
#include <stdexcept>
#include <string_view>


namespace standalone {

std::string_view ModelId(Model model) {
    switch(model) {
    case Model::Neo: return "Neo";
    case Model::Neo2: return "Neo2";
    case Model::AS3000: return "3000";
    }
    throw std::invalid_argument("Unknown model");
}

Model ParseModel(std::string_view id) {
    if(id == "Neo" || id == "asmaneo" || id == "asneo1") return Model::Neo;
    // Lowercase neo historically selected the 4 MiB model.
    if(id == "Neo2" || id == "neo" || id == "asmaneo2" || id == "asneo") return Model::Neo2;
    if(id == "3000" || id == "as3000" || id == "asma3k") return Model::AS3000;
    throw std::invalid_argument("Expected model Neo, Neo2 or 3000");
}

size_t AppletCeiling(Model model, const Bytes& flash) {
    if(flash.size() != FlashSize(model)) throw std::runtime_error("Wrong flash geometry");
    if(!IsNeo(model)) return 0xc0000;
    // Match System 3.15 at $417094: on <=2 MiB boards, a zero
    // SmallROM revision tens byte reserves the final 64 KiB.
    return flash.size() <= 0x200000 && !flash[0x414] ? 0x1f0000 : flash.size();
}

size_t AppletPosition(Model model, const Bytes& flash, const Bytes& applet) {
    bool neo = IsNeo(model);
    size_t pos = neo ? 0x70000 : 0x8000;
    // The update package's compatibility segment at $5ffc00 is not
    // free applet space, even when the native ceiling extends beyond it.
    size_t end = std::min(AppletCeiling(model, flash), size_t(0x1ffc00));
    auto valid = [](const uint8_t* p, size_t available) {
        if(available < 26 || be32(p) != 0xc0ffeead) return false;
        auto size = be32(p + 4);
        return size >= 26 && !(size & 1) && size <= available && be32(p + size - 4) == 0xcafefeed;
    };
    if(flash.size() < end || !valid(applet.data(), applet.size()) ||
       be32(applet.data() + 4) != applet.size()) {
        throw std::runtime_error("Invalid SmartApplet package");
    }
    while(end - pos >= 4 && be32(&flash[pos]) == 0xc0ffeead) {
        if(!valid(&flash[pos], end - pos)) throw std::runtime_error("Invalid applet directory");
        auto size = be32(&flash[pos + 4]);
        if(std::equal(applet.begin() + 20, applet.begin() + 22, flash.begin() + pos + 20)) {
            if(size == applet.size() && std::equal(applet.begin(), applet.end(), flash.begin() + pos)) return pos;
            throw std::runtime_error("Another applet has this ID");
        }
        pos += size;
    }
    if(applet.size() > end - pos ||
       !std::all_of(flash.begin() + pos, flash.begin() + pos + applet.size(),
                    [](uint8_t b) { return b == 255; })) {
        throw std::runtime_error("Not enough erased flash");
    }
    return pos;
}

Media Assemble(Model model, const Bytes& small, const Bytes& system,
               const Bytes& word, const Bytes& font) {
    Media media{model, {}, font, 2166136261u};
    auto& flash = media.flash;
    if(model == Model::AS3000) {
        if(small.size()!=0x3a96 || system.size()!=0x43bf0 || font.size()!=4096)
            throw std::runtime_error("Expected AS3000 System 3.01 and KS0066 F05");
        flash.assign(0x100000, 255);
        std::copy(small.begin(), small.end(), flash.begin());
        std::copy_n(system.begin(), 0x40000, flash.begin() + 0xc0000);
        std::copy(system.begin() + 0x40000, system.end(), flash.begin() + 0x4000);
    } else {
        constexpr unsigned base = 0x400000;
        constexpr unsigned limit = 0x200000;
        if(small.size() < 8 || small.size() > 0x10000 ||
           ((small[3] | small[7]) & 1) || be32(small.data()+4) - base >= small.size())
            throw std::runtime_error("Invalid Neo reset image");
        if(system.size() < 0x70 || std::string_view((const char*)system.data()+6, 12) != "System 3 Neo")
            throw std::runtime_error("Expected Neo System 3");
        flash.assign(FlashSize(model), 255);
        std::copy(small.begin(), small.end(), flash.begin());

        // The first 1 KiB transfer includes the directory itself. Each entry
        // describes logical bytes, followed by padding to the next transfer.
        size_t consumed = 0;
        for(size_t entry = 0x50; ; entry += 8) {
            if(entry == 0x70) throw std::runtime_error("Unterminated segment directory");
            unsigned address = be32(&system[entry]);
            unsigned count = be32(&system[entry+4]);
            if(!address && !count && consumed) break;
            unsigned dest = address - base;
            if(!count || dest < small.size() || dest >= limit || count > limit - dest)
                throw std::runtime_error("Invalid Neo segment range");
            unsigned padded = (count + 1023) & ~1023u;
            if(padded > limit - dest || padded > system.size() - consumed)
                throw std::runtime_error("Incomplete Neo transfer");
            std::copy_n(system.begin()+consumed, padded, flash.begin()+dest);
            consumed += padded;
        }
    }
    if(!word.empty()) {
        auto pos = AppletPosition(model, flash, word);
        std::copy(word.begin(), word.end(), flash.begin()+pos);
    }
    for(auto byte : flash) media.identity = (media.identity ^ byte) * 16777619u;
    return media;
}
}
