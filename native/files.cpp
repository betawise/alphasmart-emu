// SPDX-License-Identifier: GPL-3.0-or-later
#include "files.h"
#include <fstream>

namespace standalone {
Bytes ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if(!file || file.tellg() < 0 || file.tellg() > 0x500000)
        throw std::runtime_error("Cannot read " + path.string());
    Bytes result(file.tellg());
    file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(result.data()), result.size()))
        throw std::runtime_error("Incomplete " + path.string());
    return result;
}

Media ReadMedia(Model model, const std::filesystem::path& path) {
    bool neo = IsNeo(model);
    auto font = path / "ks0066_f05.bin";
    if(!neo && !exists(font)) font = path.parent_path() / "ks0066/ks0066_f05.bin";
    auto small = path / (neo ? "smallos3kneorom.os3kos" : "smallos3krom.os3kos");
    // Accept MAME's historical filename, without making SmallROM a
    // hardware property. Either Neo can load either supplied SmallROM.
    if(neo && !exists(small))
        small = path / "smallos3kneorom-2005.os3kos";
    return Assemble(model, ReadFile(small),
                    ReadFile(path / (neo ? "os3kneorom.os3kos" : "os3krom.os3kos")),
                    ReadFile(path / "alphawordplus.os3kapp"), neo ? Bytes{} : ReadFile(font));
}
}
