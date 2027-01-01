// SPDX-License-Identifier: GPL-3.0-or-later
#include "machine.h"
#include "files.h"
#include <fstream>
#include <cstdio>
#include <memory>

using namespace standalone;
using moira::CPUModel;

// Test predicates for the pinned System 3.15 and AlphaWord Plus images.
constexpr u32 Document = 0x1529c;
constexpr u8 Hidden = 12;
constexpr u8 Editing = 15;
constexpr unsigned HidA = 4;
constexpr unsigned HidY = 28;
constexpr unsigned HidEnter = 40;
constexpr unsigned HidSpace = 44;

constexpr u32 CursorX = 0x5c72;
constexpr u32 CursorY = 0x5c74;
constexpr u32 CursorMode = 0x48be;
constexpr u32 Font = 0x5c68;
constexpr u32 Idle = 0x426752;
constexpr u32 MainEntry = 0x46ffa2;
constexpr u32 WordEntry = Applet + 0x94;
constexpr unsigned KeyTicks = Crystal / 10;

void Require(bool condition, const char* message) {
    if(!condition) {
        throw std::runtime_error(message);
    }
}

struct Session {
    Machine cpu;
    Board& board = cpu.board;
    unsigned wordSteps = 0;

    template<class Predicate>
    void Until(const char* phase, Predicate ready) {
        auto deadline = board.ticks + 12 * Crystal;
        for(unsigned count = 0; count < 100000000 && board.ticks < deadline; ++count) {
            if(ready()) {
                return;
            }
            u32 pc = cpu.getPC();
            if(pc >= Applet && pc < Applet + WordSize) {
                ++wordSteps;
            }
            cpu.Step();
        }
        throw std::runtime_error(phase);
    }

    bool Cursor(unsigned x, unsigned y, u8 mode) {
        return cpu.read16(CursorX) == x && cpu.read16(CursorY) == y &&
               cpu.read8(CursorMode) == mode && cpu.read32(Font) == 0x44af8e;
    }

    // Dwell is part of the physical stimulus. Every resulting state has
    // a separate predicate and deadline independent of these key timings.
    void Press(unsigned hid) {
        for(bool down : {true, false}) {
            board.Key(hid, down);
            auto end = board.ticks + KeyTicks;
            Until("key transition", [&] { return board.ticks >= end; });
        }
    }

    void Boot(const char* path) {
        board.Load(ReadMedia(Model::Neo2, path));
        cpu.setModel(CPUModel::M68000);
        cpu.reset();
        Require(cpu.getAddrMask() == 0xffffffff && cpu.getPC() == 0x40042a, "reset");
        Until("System 3.15 entry", [&] { return cpu.getPC() == MainEntry; });
        puts("System 3.15 reached 0x46ffa2");
        Until("initialization prompt", [&] {
            return Cursor(138, 48, Hidden) && cpu.getPC() >= 0x423900 && cpu.getPC() < 0x423b00;
        });
        Press(HidY);
        Until("confirmation prompt", [&] {
            return Cursor(210, 48, Hidden) && cpu.getPC() >= 0x423900 && cpu.getPC() < 0x423b00;
        });
        Press(HidEnter);
        Until("AlphaWord entry", [&] { return cpu.getPC() == WordEntry; });
        puts("AlphaWord Plus reached 0x470094");
        Until("editor", [&] { return cpu.getPC() == Idle && Cursor(0, 0, Editing); });
        Require(wordSteps != 0, "no AlphaWord execution");
        printf("Editor ready after %llu crystal ticks, %u AlphaWord instructions\n",
               static_cast<unsigned long long>(board.ticks), wordSteps);
    }

    void Type(const std::string& text) {
        unsigned x = 0;
        for(char c : text) {
            unsigned before = wordSteps;
            Press(c == ' ' ? HidSpace : c - 'a' + HidA);
            x += 6;
            Until("typing", [&] {
                return wordSteps > before && cpu.getPC() == Idle && Cursor(x, 0, Editing);
            });
        }
    }

    void SetCursor(u8 mode) {
        constexpr u32 Code = 0x3ff00;
        constexpr u32 Stack = 0x3fe00;
        cpu.write16(Code, 0xa018);
        cpu.write16(Code + 2, 0x60fe);
        cpu.write32(Stack, Code + 2);
        cpu.write32(Stack + 4, mode);
        cpu.setSR(0x2700);
        cpu.setA(7, Stack);
        cpu.jump(Code);
        Until("SetCursorMode return", [&] { return cpu.getPC() == Code + 2; });
        Require(cpu.read8(CursorMode) == mode, "SetCursorMode state");
    }

    void Capture(const char* path, const std::string& text) {
        Require(Cursor(text.size() * 6, 0, Editing) && cpu.getPC() == Idle &&
                (cpu.getSR() & 0x2000), "editor geometry or CPU state");
        Require(std::equal(text.begin(), text.end(), board.ram.begin() + Document),
                "AlphaWord document RAM");
        printf("Document at 0x%x, cursor (%zu,0), %u rejected NOR writes\n",
               Document, text.size() * 6, board.nor.rejected_commands());
        // The only injected code is a test-only SetCursorMode call after
        // editing. Preserve the CPU (including prefetch) and all guest RAM.
        auto saved = std::make_unique<Machine>();
        saved->copyState(cpu);
        auto memory = std::make_unique<decltype(board.ram)>(board.ram);
        u8 original = cpu.read8(CursorMode);
        SetCursor(Hidden);
        std::ofstream file(path, std::ios::binary);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        for(unsigned i = 0; i < 3; ++i) {
            auto next = board.ticks + Crystal / 60;
            Until("LCD sample", [&] { return board.ticks >= next; });
            Require(cpu.read8(CursorMode) == Hidden, "cursor visible");
            for(const auto& lcd : board.lcd) {
                Require(lcd.on && !lcd.all, "panel disabled");
                file.write(reinterpret_cast<const char*>(lcd.ram.data()), lcd.ram.size());
                // NeoLCD.lua order. No reset pin is asserted on this board.
                std::array<u8, 7> flags{lcd.start, lcd.on, lcd.adc, lcd.flip, lcd.reverse, lcd.all, 0};
                for(u8 value : flags) {
                    file.put(value);
                }
            }
        }
        file.close();
        SetCursor(original);
        board.ram = *memory;
        cpu.copyState(*saved);
        Require(cpu.checksum() == saved->checksum(), "guest restore");
    }
};

// Use real instruction fetch and operands to detect a 24-bit Moira build.
// The high GPIO and the two LCD ports must never write low SRAM.
void SelfTest(Machine& cpu) {
    cpu.setModel(CPUModel::M68000);
    cpu.write32(0, 0x7fff0);
    cpu.write32(4, 0x1000);
    constexpr u16 program[] = {
        0x11fc, 0x005a, 0xf408,          // move.b #$5a,($f408).w
        0x13fc, 0x00a5, 0, 0xf408,       // move.b #$a5,($f408).l
        0x13fc, 0x0081, 0x0100, 0x0001,  // right DDRAM
        0x13fc, 0x0042, 0x0100, 0x8001,  // left DDRAM
        0x60fe
    };
    u32 address = 0x1000;
    for(u16 word : program) {
        cpu.write16(address, word);
        address += 2;
    }
    cpu.reset();
    for(int i = 0; i < 4; ++i) {
        cpu.Step();
    }
    Require(cpu.read8(0xfffff408) == 0x5a && cpu.read8(0xf408) == 0xa5, "GPIO alias");
    Require(cpu.board.lcd[1].ram[0] == 0x81 && cpu.board.lcd[0].ram[0] == 0x42 &&
            cpu.read32(0) == 0x7fff0 && cpu.read8(0x8001) == 0, "LCD alias");
    auto& vz = cpu.board.vz;
    cpu.write16(0xfffff604, 10);
    cpu.write16(0xfffff600, 0x13);
    cpu.board.Advance(32);
    Require(cpu.read16(0xfffff608) == 2 && cpu.read16(0xfffff608) == 2, "compare");
    Require((vz.pending() & 2) && !vz.irq_at_level(6), "masked timer");
    cpu.write16(0xfffff306, 0xfffd);
    Require(vz.irq_at_level(6), "unmasked timer");
    cpu.write16(0xfffff600, 0x103);
    cpu.board.Advance(65534);
    Require(cpu.read16(0xfffff608) == 0, "timer wrap");
    cpu.write8(Usb, 0x80);
    Require(cpu.read16(Usb)==0x80, "USB byte port");
    cpu.board.classic = true;
    cpu.board.flash.assign(0x100000, 255);
    cpu.write8(Flash, 0x90);
    Require(cpu.read16(Flash)==0x8999, "Micron ID");
    cpu.write8(Flash, 0xff);
    cpu.write16(0xfffff110, 0x8000);
    cpu.write8(Flash, 0x90);
    Require(cpu.read16(Flash)==0xffff, "CSA read only");
    cpu.write16(0xfffff110, 0);
    cpu.write8(Flash, 0x40);
    cpu.write8(Flash+0x4000, 0x5a);
    Require(cpu.read8(Flash)==0, "program busy");
    cpu.board.Advance(192);
    Require(cpu.read8(Flash)==0x80, "program ready");
    cpu.write8(Flash, 0xff);
    Require(cpu.read8(Flash+0x4000)==0x5a, "byte program");
    cpu.board.flash[0x6000] = 0;
    cpu.write8(Flash, 0x20);
    cpu.write8(Flash+0x4001, 0xd0);
    cpu.board.ez.nor.Advance(cpu.board.flash, 8000000);
    cpu.write8(Flash, 0xff);
    Require(cpu.read8(Flash+0x4000)==255 && cpu.read8(Flash+0x6000)==0, "erase boundary");
    puts("PASS USB byte port, AS3000 flash ID, protection, program and erase");
    puts("PASS 32-bit board bus, independent LCDs, timer compare, IRQ mask and wrap");
}

static Session session;

int main(int argc, char** argv) try {
    if(argc == 2 && std::string(argv[1]) == "--self-test") {
        SelfTest(session.cpu);
        return 0;
    }
    Require(argc == 4, "usage: neo FIRMWARE TEXT RECORD");
    std::string text = argv[2];
    Require(!text.empty() && text.size() < 44 &&
            text.find_first_not_of("abcdefghijklmnopqrstuvwxyz ") == std::string::npos,
            "expected 1-43 lowercase letters or spaces");
    Require(!std::filesystem::exists(argv[3]), "record already exists");
    session.Boot(argv[1]);
    session.Type(text);
    session.Capture(argv[3], text);
} catch(std::exception& e) {
    auto& cpu = session.cpu;
    fprintf(stderr, "%s at PC=%x, tick=%llu, cursor=(%d,%d), mode=%x\n",
            e.what(), cpu.getPC(), static_cast<unsigned long long>(cpu.board.ticks),
            cpu.read16(CursorX), cpu.read16(CursorY), cpu.read8(CursorMode));
    return 1;
}
