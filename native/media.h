// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <stdexcept>
#include <string_view>

namespace standalone {
using Bytes = std::vector<uint8_t>;

inline uint32_t be32(const uint8_t* bytes) {
    uint32_t result = 0;
    for(int i = 0; i < 4; ++i) result = (result << 8) | bytes[i];
    return result;
}
// Keep the first two numeric values stable for the existing WASM ABI.
enum class Model { Neo2 = 0, AS3000 = 1, Neo = 2 };

constexpr bool IsNeo(Model model) { return model != Model::AS3000; }
constexpr size_t FlashSize(Model model) {
    return model == Model::Neo ? 0x200000 : model == Model::Neo2 ? 0x400000 : 0x100000;
}
constexpr size_t RamSize(Model model) { return IsNeo(model) ? 0x80000 : 0x40000; }
std::string_view ModelId(Model model);
Model ParseModel(std::string_view id);
// The System 3.15 native ceiling depends on capacity and the loaded SmallROM.
size_t AppletCeiling(Model model, const Bytes& flash);
size_t AppletWritableEnd(Model model, const Bytes& flash);
enum class NeoSystem { Unknown, V32, V34, V37, V38SC, V315 };
NeoSystem IdentifyNeoSystem(const Bytes& flash);
bool NeoUsbDriverMatches(Model model, const Bytes& flash);

struct Media {
    Model model;
    Bytes flash, font;
    uint32_t identity;
};

struct Storage {
    Bytes flash, ram;
};

Media Assemble(Model model, const Bytes& small, const Bytes& system,
               const Bytes& word, const Bytes& font = {});
std::size_t AppletPosition(Model model, const Bytes& flash, const Bytes& applet);
bool AppletMatches(const Bytes& flash, std::size_t position, const Bytes& applet);
}
