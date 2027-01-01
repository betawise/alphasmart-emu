// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <stdexcept>

namespace standalone {
using Bytes = std::vector<uint8_t>;

inline uint32_t be32(const uint8_t* bytes) {
    uint32_t result = 0;
    for(int i = 0; i < 4; ++i) result = (result << 8) | bytes[i];
    return result;
}
enum class Model { Neo, AS3000 };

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
