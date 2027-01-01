// SPDX-License-Identifier: GPL-3.0-or-later
#include "media.h"
#include <algorithm>
#include <iostream>

using namespace standalone;

void Require(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

void Put(Bytes& image, size_t offset, uint32_t value) {
    for(unsigned i = 0; i < 4; ++i) image[offset + i] = value >> (24 - 8*i);
}

int main() try {
    for(auto model : {Model::Neo, Model::AS3000}) {
        for(size_t length : {154, 156}) {
            Bytes package(length, 0);
            Put(package, 0, 0xc0ffeead);
            Put(package, 4, length);
            Put(package, length - 4, 0xcafefeed);
            package[20] = 0xa1;
            package[21] = 0xa0;
            Bytes flash(model == Model::Neo ? 0x400000 : 0x100000, 255);
            const size_t start = model == Model::Neo ? 0x70000 : 0x8000;
            Require(AppletPosition(model, flash, package) == start, "empty directory");
            Require(!AppletMatches(flash, start, package), "erased flash matched");
            std::copy(package.begin(), package.end(), flash.begin() + start);
            Require(AppletMatches(flash, start, package), "exact package");
            Require(AppletPosition(model, flash, package) == start, "exact duplicate");
            const size_t stored = (length + 3) & ~size_t(3);
            Put(flash, start + 4, stored);
            Require(AppletMatches(flash, start, package), "Manager length alignment");
            Require(AppletPosition(model, flash, package) == start, "aligned duplicate");
            Bytes next = package;
            next[21]++;
            Require(AppletPosition(model, flash, next) == start + stored,
                    "walk past aligned footer");
            flash[start + 24] ^= 1;
            Require(!AppletMatches(flash, start, package), "changed payload matched");
            bool rejected = false;
            try { AppletPosition(model, flash, package); }
            catch(const std::runtime_error&) { rejected = true; }
            Require(rejected, "conflicting ID accepted");
            flash[start + 24] ^= 1;
            if(stored != length) {
                flash[start + length] = 0;
                Require(!AppletMatches(flash, start, package), "changed padding matched");
                flash[start + length] = 255;
            }
            Require(!AppletMatches(flash, flash.size(), package), "missing header matched");
            Require(!AppletMatches(flash, flash.size() + 1, package), "invalid offset matched");
            Require(!AppletMatches(flash, start, {}), "empty package matched");
            Put(flash, start + 4, 0xfffffffc);
            Require(!AppletMatches(flash, start, package), "oversized image matched");
        }
    }
    std::cout << "PASS exact and Manager-aligned applet images on both models\n";
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
