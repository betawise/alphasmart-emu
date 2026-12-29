// SPDX-License-Identifier: GPL-3.0-or-later
#include "dragonball.h"
#include "flash.h"
#include <iostream>

using namespace standalone;

namespace {
void Check(bool ok, const char* reason) {
    if(!ok) throw std::runtime_error(reason);
}

void Clocks() {
    DragonBall chip;
    chip.write_word(0x306, 0, 0xffff);
    chip.write_word(0x314, 5, 7);
    chip.write_word(0x610, 0x11, 255);
    chip.compare(1);
    chip.write_word(0x61a, 0, 255);
    Check(chip.irq_at_level(5) && chip.Read(0x61a) == 1, "T2 premature clear");
    chip.write_word(0x61a, 0, 0xff00);
    Check(chip.irq_at_level(5), "T2 wrong lane");
    chip.write_word(0x61a, 0, 255);
    Check(!chip.active(), "T2 acknowledge");

    chip.write_word(0xb00, 0x173b, 0xffff); // 23:59:59, day 511
    chip.write_word(0xb02, 59, 0xffff);
    chip.write_word(0xb1a, 511, 0xffff);
    chip.write_word(0xb10, 4, 0xffff); // alarm at day zero, midnight
    for(unsigned tick=1; tick<32768; ++tick) chip.advance_clk32();
    Check(!chip.active() && chip.Read(0xb02) == 59, "early alarm");
    chip.advance_clk32();
    Check(chip.Read(0xb00) == 0 && chip.Read(0xb02) == 0 && chip.Read(0xb1a) == 0,
          "calendar rollover");
    Check(chip.irq_at_level(4) && chip.Read(0xb0e) == 0xff3e, "alarm or RTI");
    chip.write_word(0xb0e, 4, 255);
    Check(!chip.active() && chip.Read(0xb0e) == 0xff3a, "RTC write-one clear");
}

void Nor() {
    Bytes image(4 << 20, 255);
    NeoFlash chip;
    auto unlock = [&] {
        chip.Write(image, 0xaaa, 0xaa00, 0xff00);
        chip.Write(image, 0x554, 0x55, 0xff);
    };
    chip.Write(image, 0xaa, 0x98);
    Check(chip.Read(image, 32) == 'Q' && chip.Read(image, 0x4e) == 22, "CFI geometry");
    chip.Write(image, 0, 0xf0);
    unlock();
    chip.Write(image, 0xaaa, 0x90);
    Check(chip.Read(image, 2) == 0x2257, "flash ID");
    chip.Write(image, 0, 0xf0);
    unlock();
    chip.Write(image, 0xaaa, 0x20);
    for(auto value : {0xf0,0x0f}) {
        chip.Write(image, 0, 0xa0);
        chip.Write(image, 0x2000, value);
    }
    chip.Write(image, 0, 0x90);
    chip.Write(image, 0, 0);
    Check(chip.Read(image, 0x2000) == 0, "bypass programming");
    for(unsigned address : {0x2000,0x10000}) {
        unsigned end = address*2;
        image[address-1] = image[end-1] = image[end] = 0;
        unlock();
        chip.Write(image, 0xaaa, 0x80);
        unlock();
        chip.Write(image, address+2, 0x30);
        Check(image[address-1] == 0 && image[address] == 255 &&
              image[end-1] == 255 && image[end] == 0, "erase boundary");
    }
    image.resize(0x200000);
    chip.Write(image, 0xaa, 0x98);
    Check(chip.Read(image, 0x4e) == 21 && chip.Read(image, 0x58) == 4, "2 MiB CFI");
    chip.Write(image, 0, 0xf0);
    unlock();
    chip.Write(image, 0xaaa, 0x90);
    Check(chip.Read(image, 2) == 0x2249, "2 MiB device ID");
    chip.Write(image, 0, 0xf0);
    image[0] = image[0x3fff] = image[0x4000] = 0;
    unlock();
    chip.Write(image, 0xaaa, 0x80);
    unlock();
    chip.Write(image, 0x2000, 0x30);
    Check(image[0] == 255 && image[0x3fff] == 255 && !image[0x4000], "16 KiB boot sector");
}

void Packages() {
    Bytes loader{0,7,255,240,0,64,0,6};
    Bytes system(1024);
    std::string label = "System 3 Neo";
    std::copy(label.begin(), label.end(), system.begin()+6);
    system[0x51] = 0x41;
    system[0x57] = 1;
    Bytes app(0x88);
    auto put = [&](unsigned offset, uint32_t word) {
        for(int i = 0; i < 4; ++i) app[offset+i] = word >> (24-8*i);
    };
    put(0, 0xc0ffeead);
    put(4, app.size());
    put(app.size()-4, 0xcafefeed);
    auto assemble = [&] { return Assemble(Model::Neo, loader, system, app); };
    auto valid = assemble();
    Check(valid.flash[0x10006] == 'S' && valid.flash[0x103ff] == 0, "segment rounding");
    auto reject = [&] {
        try { assemble(); } catch(const std::runtime_error&) { return; }
        throw std::runtime_error("invalid segment accepted");
    };
    system[0x51] = 0x40;
    reject();
    system[0x51] = 0x41;
    system.pop_back();
    reject();
}
}

int main() try {
    Clocks();
    Nor();
    Packages();
    std::cout << "PASS DragonBall timers, RTC, NOR and segment mapping\n";
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
