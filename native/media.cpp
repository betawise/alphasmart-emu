// SPDX-License-Identifier: GPL-3.0-or-later
#include "media.h"
#include <algorithm>
#include <stdexcept>
#include <string_view>


namespace standalone {
namespace {
bool ValidApplet(const uint8_t* bytes, size_t available) {
    if(available < 26 || be32(bytes) != 0xc0ffeead) return false;
    auto size = be32(bytes + 4);
    if(size < 26 || (size & 1) || size > available) return false;
    if(be32(bytes + size - 4) == 0xcafefeed) return true;
    // Manager rounds the stored length to a longword, leaving the original
    // footer before two erased bytes for a word-aligned input package.
    return size >= 28 && !(size & 3) && be32(bytes + size - 6) == 0xcafefeed &&
           bytes[size - 2] == 255 && bytes[size - 1] == 255;
}
}

bool AppletMatches(const Bytes& flash, size_t position, const Bytes& applet) {
    if(position > flash.size() || flash.size() - position < 26 ||
       !ValidApplet(applet.data(), applet.size()) ||
       be32(applet.data() + 4) != applet.size() ||
       !ValidApplet(flash.data() + position, flash.size() - position)) return false;
    const auto stored = flash.data() + position;
    const auto size = be32(stored + 4);
    if(size != applet.size() && size != ((applet.size() + 3) & ~size_t(3))) return false;
    return std::equal(applet.begin() + 8, applet.end(), stored + 8) &&
           std::all_of(stored + applet.size(), stored + size,
                       [](uint8_t byte) { return byte == 255; });
}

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

NeoSystem IdentifyNeoSystem(const Bytes& flash) {
    struct Build { unsigned base; std::string_view date; NeoSystem system; };
    constexpr Build builds[] = {
        {0x1c0000, "Mar 20 2006, 12:12:10", NeoSystem::V32},
        {0x10000, "Sep 06 2007, 11:13:31", NeoSystem::V34},
        {0x10000, "Oct 16 2008, 16:38:33", NeoSystem::V37},
        {0x10000, "Jun 15 2009, 14:37:31", NeoSystem::V38SC},
        {0x10000, "Jul 11 2013, 09:44:53", NeoSystem::V315}
    };
    const std::string_view bytes(reinterpret_cast<const char*>(flash.data()), flash.size());
    for(const auto& build : builds)
        if(bytes.size() > build.base + 0x30 && bytes.substr(build.base+6,12) == "System 3 Neo" &&
           bytes.substr(build.base+0x19,build.date.size()) == build.date) return build.system;
    return NeoSystem::Unknown;
}

bool NeoUsbDriverMatches(Model model, const Bytes& flash) {
    if(!IsNeo(model)) return true;
    auto system = IdentifyNeoSystem(flash);
    if(system == NeoSystem::Unknown) return true;
    if(system != NeoSystem::V315) return model == Model::Neo;
    // System 3.15 chooses the 1763 at decimal SmallROM revision 14.
    bool isp1763 = unsigned(flash[0x414])*10 + flash[0x415] >= 14;
    return (model == Model::Neo2) == isp1763;
}

size_t AppletCeiling(Model model, const Bytes& flash) {
    if(flash.size() != FlashSize(model)) throw std::runtime_error("Wrong flash geometry");
    if(!IsNeo(model)) return 0xc0000;
    if(IdentifyNeoSystem(flash) == NeoSystem::V32) return 0x1c0000;
    // Match System 3.15 at $417094: on <=2 MiB boards, a zero
    // SmallROM revision tens byte reserves the final 64 KiB.
    return flash.size() <= 0x200000 && !flash[0x414] ? 0x1f0000 : flash.size();
}

size_t AppletWritableEnd(Model model, const Bytes& flash) {
    // The update package's compatibility segment begins at $5ffc00.
    return std::min(AppletCeiling(model, flash), size_t(0x1ffc00));
}

size_t AppletPosition(Model model, const Bytes& flash, const Bytes& applet) {
    size_t pos = 0x8000;
    if(IsNeo(model)) {
        switch(IdentifyNeoSystem(flash)) {
        case NeoSystem::V32: break; // Old directory below high-flash System.
        case NeoSystem::V34: case NeoSystem::V37: case NeoSystem::V38SC:
            pos = 0x50000;
            break;
        default:
            pos = 0x70000;
            break;
        }
    }
    size_t end = AppletWritableEnd(model, flash);
    if(flash.size() < end || !ValidApplet(applet.data(), applet.size()) ||
       be32(applet.data() + 4) != applet.size()) {
        throw std::runtime_error("Invalid SmartApplet package");
    }
    while(end - pos >= 4 && be32(&flash[pos]) == 0xc0ffeead) {
        if(!ValidApplet(&flash[pos], end - pos)) throw std::runtime_error("Invalid applet directory");
        auto size = be32(&flash[pos + 4]);
        if(std::equal(applet.begin() + 20, applet.begin() + 22, flash.begin() + pos + 20)) {
            if(AppletMatches(flash, pos, applet)) return pos;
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

        // Packaged systems normally pad each segment to 1 KiB. The earlier
        // high-flash layout ends with a compact secondary marker and trailer.
        bool compact = system.size() == 0x40018 && be32(&system[0x50]) == 0x5c0000 &&
                       be32(&system[0x54]) == 0x40000 && be32(&system[0x58]) == 0x406000 &&
                       be32(&system[0x5c]) == 0x14 && !be32(&system[0x60]) && !be32(&system[0x64]);
        size_t consumed = 0;
        for(size_t entry = 0x50; ; entry += 8) {
            if(entry == 0x70) throw std::runtime_error("Unterminated segment directory");
            unsigned address = be32(&system[entry]);
            unsigned count = be32(&system[entry+4]);
            if(!address && !count && consumed) break;
            unsigned dest = address - base;
            if(!count || dest < small.size() || dest >= limit || count > limit - dest)
                throw std::runtime_error("Invalid Neo segment range");
            unsigned padded = compact ? count : (count + 1023) & ~1023u;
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
