// SPDX-License-Identifier: GPL-3.0-or-later
#include "dragonball.h"
#include "flash.h"
#include "machine.h"
#include "emulator.h"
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
    chip.write_word(0x202, 0x4000, 0xff00);
    auto locked = chip.Read(0x202);
    chip.write_word(0x202, 0, 0xffff);
    Check((locked & 0x4000) && chip.Read(0x202) == locked, "PLL lock must remain set");
}

void LcdBusy() {
    CharacterLcd lcd;
    lcd.Strobe(2); // Enter four-bit mode.
    lcd.Strobe(0);
    lcd.Strobe(1); // Clear display.
    Check(lcd.Strobe(16) == 8 && lcd.Strobe(16) == 0, "KS0066 busy and address lanes");
    constexpr unsigned clearCycles = (410*CharacterLcd::CpuHz + CharacterLcd::LcdHz-1)/CharacterLcd::LcdHz;
    lcd.Tick(clearCycles-1);
    Check(lcd.Strobe(16) == 8 && lcd.Strobe(16) == 0, "KS0066 clear finished too early");
    lcd.Tick(1);
    Check(lcd.Strobe(16) == 0 && lcd.Strobe(16) == 0, "KS0066 remained busy after clear");
}

void Serial() {
    for(unsigned channel = 0; channel < 2; ++channel) {
        Machine machine;
        auto& board = machine.board;
        auto& uart = board.uart[channel];
        const u32 base = Board::UartBase + channel*16;
        const u32 pending = channel ? 0x1000 : 4;
        // Divide SYSCLK by 16*2*54, with a fixed independent peer rate.
        unsigned baud = board.ClockHz() / (16*2*54);
        uart.Attach(baud, channel == 1, 8, false, false);
        machine.write16(base+2, 0x010b);
        machine.write16(base+8, channel ? 0x0060 : 0x0040);
        machine.write16(base, 0xe188);
        machine.write16(base+6, 0x00a5);
        constexpr u8 incoming[] = {0x00, 0x96, 0xff};
        uart.Queue(incoming);
        auto advance = [&](unsigned microseconds) {
            board.Advance(uint64_t(board.ClockHz())*microseconds/1000000);
        };
        advance(300);
        Check(!(board.vz.pending() & pending) && uart.TakeOutput().empty(), "UART frame finished early");
        advance(4000);
        Check((board.vz.pending() & pending) && uart.TakeOutput() == Bytes{0xa5}, "UART transfer and IRQ");
        Check(machine.read8(base+4) & 0x20, "UART RX status byte");
        for(auto byte : incoming) {
            unsigned received = machine.read16(base+4);
            if(received != (0x2000u | byte))
                throw std::runtime_error("UART " + std::to_string(channel+1) +
                    " RX word " + std::to_string(received) + " for byte " + std::to_string(byte));
        }
        Check(!(board.vz.pending() & pending), "UART IRQ still asserted after draining RX");
        uart.Queue(std::span(incoming).first(1));
        for(unsigned i = 0; i < 60; ++i) advance(100);
        Check(machine.read16(base+4) == 0x3000, "UART old data timeout");
    }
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
    auto assemble = [&] { return Assemble(Model::Neo2, loader, system, app); };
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

void Models() {
    for(auto model : {Model::Neo, Model::Neo2, Model::AS3000})
        Check(ParseModel(ModelId(model)) == model, "model ID round trip");
    Check(ParseModel("asneo") == Model::Neo2 && ParseModel("neo") == Model::Neo2,
          "legacy Neo2 ID changed meaning");
    Check(ParseModel("asmaneo") == Model::Neo, "legacy Neo ID");
    for(auto model : {Model::Neo, Model::Neo2}) {
        Bytes flash(FlashSize(model), 255);
        for(unsigned revision : {0u, 1u}) {
            flash[0x414] = revision;
            Board board;
            board.Load(Media{model, flash, {}, 123});
            Check(board.usb.legacy.has_value() == (model == Model::Neo),
                  "SmallROM changed the USB hardware");
            auto media = Media{model, flash, {}, 123};
            Emulator emulator(media);
            auto saved = emulator.Save();
            emulator.Reset();
            Check(emulator.Device() == model && emulator.Save() == saved, "model reset/session");
            media.model = model == Model::Neo ? Model::Neo2 : Model::Neo;
            bool rejected = false;
            try { Emulator other(media, saved); }
            catch(const std::runtime_error&) { rejected = true; }
            Check(rejected, "cross-model session accepted");
        }
        for(unsigned revision : {0u, 1u}) {
            flash[0x414] = revision;
            const size_t ceiling = model == Model::Neo && !revision ? 0x1f0000 : flash.size();
            Check(AppletCeiling(model, flash) == ceiling, "SmallROM applet ceiling");
            // Make an existing package fill the directory almost to the
            // ceiling; the remaining candidate must not cross its boundary.
            const size_t end = std::min(ceiling, size_t(0x1ffc00));
            auto put = [](Bytes& bytes, size_t offset, uint32_t value) {
                for(int i = 0; i < 4; ++i) bytes[offset+i] = value >> (24-i*8);
            };
            auto package = [&](size_t size, unsigned id) {
                Bytes bytes(size, 0);
                put(bytes, 0, 0xc0ffeead);
                put(bytes, 4, size);
                bytes[21] = id;
                put(bytes, size-4, 0xcafefeed);
                return bytes;
            };
            auto first = package(end - 0x70000 - 0x88, 1);
            std::copy(first.begin(), first.end(), flash.begin() + 0x70000);
            auto last = package(0x88, 2);
            Check(AppletPosition(model, flash, last) == end - last.size(), "last applet slot");
            auto tooBig = package(0x8a, 2);
            bool rejected = false;
            try { AppletPosition(model, flash, tooBig); }
            catch(const std::runtime_error&) { rejected = true; }
            Check(rejected, "applet crossed reserved flash boundary");
            std::fill(flash.begin() + 0x70000, flash.begin() + end, 255);
        }
    }
}
}

int main() try {
    Clocks();
    LcdBusy();
    Serial();
    Nor();
    Packages();
    Models();
    std::cout << "PASS DragonBall timers, RTC, NOR and segment mapping\n";
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
