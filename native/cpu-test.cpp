// SPDX-License-Identifier: GPL-3.0-or-later
// CPU regressions and a shared physical display replay.
#include "machine.h"
#include "emulator.h"
#include "files.h"
#include <bit>
#include <iostream>
#include <memory>
#include <string_view>

#ifdef ALPHA_MUSASHI
extern "C" unsigned m68k_read_memory_8(unsigned address);
#endif

using namespace standalone;

namespace {
void Require(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

#ifdef ALPHA_UNICORN
void CheckNeoDisplay() {
    auto cpu = std::make_unique<Machine>();
    cpu->Store<true>(0, 7);
    cpu->Store<true>(2, 0xfff0);
    cpu->Store<true>(6, 0x1000);
    constexpr u16 program[] = {
        0x13fc, 0x0081, 0x0100, 0x0001, // MOVE.B #$81,$01000001
        0x13fc, 0x0042, 0x0100, 0x8001, // MOVE.B #$42,$01008001
        0x4e72, 0x2700
    };
    u32 address = 0x1000;
    for(auto word : program) {
        cpu->Store<true>(address, word);
        address += 2;
    }
    cpu->Start();
    cpu->RunUntil(10);
    auto& board = cpu->board;
    Require(cpu->isStopped() && board.lcd[1].ram[0] == 0x81 && board.lcd[0].ram[0] == 0x42 &&
            be32(board.ram.data()) == 0x7fff0 && !board.ram[0x8001], "Neo LCD mapping");
}

void CheckFlashRewrite() {
    auto cpu = std::make_unique<Machine>();
    cpu->Store<true>(0, 7);
    cpu->Store<true>(2, 0xfff0);
    cpu->Store<true>(6, 0x1000);
    auto& flash = cpu->board.flash;
    flash[0x10000] = 0x70; // MOVEQ #3,D0 then RTS
    flash[0x10001] = 3;
    flash[0x10002] = 0x4e;
    flash[0x10003] = 0x75;
    constexpr u16 program[] = {
        0x4eb9, 0x0041, 0x0000,
        0x11c0, 0x0800,                 // Save first result
        0x33fc, 0x00aa, 0x0040, 0x0aaa, // Unlock and program NOR
        0x33fc, 0x0055, 0x0040, 0x0554,
        0x33fc, 0x00a0, 0x0040, 0x0aaa,
        0x33fc, 0x7001, 0x0041, 0x0000, // MOVEQ #1,D0
        0x4eb9, 0x0041, 0x0000,
        0x11c0, 0x0801,
        0x4e72, 0x2700
    };
    u32 address = 0x1000;
    for(auto word : program) {
        cpu->Store<true>(address, word);
        address += 2;
    }
    cpu->Start();
    cpu->RunUntil(1000);
    Require(cpu->isStopped() && flash[0x10001] == 1 && cpu->Fetch<true>(0x800) == 0x0301,
            "execution after NOR rewrite");
}

void CheckInterrupt() {
    auto cpu = std::make_unique<Machine>();
    auto& board = cpu->board;
    board.classic = true;
    board.ram.resize(0x40000);
    board.flash.resize(0x100000);
    cpu->Store<true>(0, 3);
    cpu->Store<true>(2, 0xfff0);
    cpu->Store<true>(6, 0x1000);
    cpu->Store<true>(0x46 * 4 + 2, 0x2000);
    cpu->Store<true>(32 * 4 + 2, 0x2200);
    auto put = [&](u32 address, std::initializer_list<u16> code) {
        for(auto word : code) {
            cpu->Store<true>(address, word);
            address += 2;
        }
    };
    put(0x1000, {
        0x4e72, 0x2015,         // STOP with X, Z and C set
        0x40f8, 0x0800,         // MOVE.W SR,$800 after RTE
        0x4e40,                 // TRAP #0
        0x11fc, 0x0042, 0x0803, // MOVE.B #$42,$803
        0x4e72, 0x2700
    });
    put(0x2000, {
        0x31fc, 0xffff, 0xf306, // Mask further interrupts
        0x4e73                  // RTE
    });
    put(0x2200, {0x11fc, 0x0035, 0x0802, 0x4e73});
    cpu->Start();
    cpu->RunUntil(10);
    Require(cpu->isStopped() && !be32(board.ram.data() + 0x800), "initial STOP");
    board.vz.write_word(0xf300, 0x4000, 0xffff);
    board.vz.write_word(0xf306, 0xfffd, 0xffff);
    auto& timer = board.vz.timer_state(0);
    timer.ctl = 0x19;
    timer.cmp = 15;
    cpu->RunUntil(24);
    Require(cpu->isStopped() && !be32(board.ram.data() + 0x800), "early timer wake");
    cpu->RunUntil(64);
    Require(cpu->isStopped() && be32(board.ram.data() + 0x800) == 0x20153542,
            "timer wake, SR restoration or TRAP return");
}
#else
void Prepare(Machine& cpu, unsigned count) {
    // Read the odd flash lane, exercise two high addresses, then compute
    // a rolling checksum. An incorrect comparison spins until the deadline.
    constexpr u16 program[] = {
        0x7000,                         // moveq #0,d0
        0x1039, 0x0040, 0x0001,         // move.b $400001,d0
        0x0c00, 0x0035, 0x6600, 0x0026, // cmpi.b #$35,d0 / bne fail
        0x11fc, 0x005a, 0xf408,         // move.b #$5a,$fffff408
        0x13fc, 0x0081, 0x0100, 0x0001, // move.b #$81,$01000001
        0x2238, 0x0800,                 // move.l $800,d1
        0xe798, 0xd081, 0x5381,         // rol.l #3,d0 / add.l d1,d0 / subq.l #1,d1
        0x6600, 0xfff8,                 // bne loop
        0x21c0, 0x0804,                 // move.l d0,$804
        0x4e72, 0x2000,                 // stop #$2000
        0x60fe                          // fail: bra fail
    };
    cpu.board.flash[0] = 0xab;
    cpu.board.flash[1] = 0x35;
    cpu.Store<true>(0, 7);
    cpu.Store<true>(2, 0xfff0);
    cpu.Store<true>(6, 0x1000);
    cpu.Store<true>(0x800, count >> 16);
    cpu.Store<true>(0x802, count);
    unsigned pc = 0x1000;
    for(auto word : program) {
        cpu.Store<true>(pc, word);
        pc += 2;
    }
    // Level six interrupt via the DragonBall vector register.
    cpu.Store<true>(0x46 * 4 + 2, 0x2000);
    cpu.Store<true>(0x2000, 0x11fc); // move.b #$42,$808
    cpu.Store<true>(0x2002, 0x42);
    cpu.Store<true>(0x2004, 0x808);
    cpu.Store<true>(0x2006, 0x60fe);
    cpu.Start();
#ifdef ALPHA_MUSASHI
    // A MOVE may truncate its operand. Check the full callback result too.
    Require(m68k_read_memory_8(Flash + 1) == 0x35, "odd flash byte widened");
#endif
}

void Check(Machine& cpu, unsigned count) {
    auto& board = cpu.board;
    // The loop has four instructions per iteration. Keep host-side STOP
    // polling out of the timed loop. The longest prefix already ran 20 steps.
    for(unsigned i = 20; i < count * 4; ++i) cpu.Step();
    for(unsigned i = 0; i < 52 && !cpu.isStopped(); ++i) cpu.Step();
    Require(cpu.isStopped(), "STOP deadline");
    u32 expected = 0x35;
    for(unsigned i = count; i; --i) expected = std::rotl(expected, 3) + i;
    Require(be32(board.ram.data() + 0x804) == expected, "arithmetic or flash lane");
    Require(board.gpio[0x408] == 0x5a && board.lcd[1].ram[0] == 0x81 &&
            !board.ram[0xf408] && be32(board.ram.data()) == 0x7fff0, "address alias");
    board.vz.write_word(0xf300, 0x4000, 0xffff);
    board.vz.write_word(0xf306, 0xfffd, 0xffff);
    auto& timer = board.vz.timer_state(0);
    timer.ctl = 0x19;
    timer.cmp = 15;
    for(unsigned i = 0; i < 256 && !board.ram[0x808]; ++i) cpu.Step();
    Require(board.ram[0x808] == 0x42, "timer interrupt did not wake CPU");
    std::cout << count << " iterations, " << board.ticks << " ticks\n";
}

#endif

// Stream physical pixels to the local comparator, never to a saved session.
void Frames(Model model, const char* folder, const char* session) {
    Emulator cpu(ReadMedia(model, folder), ReadFile(session));
    auto runTo = [&](unsigned ms) {
        cpu.Run(uint64_t(ms) * Crystal / 1000 - cpu.Ticks());
    };
    for(unsigned i = 0; i <= 30; ++i) {
        runTo(8000 + i * 500);
        auto pixels = cpu.Frame();
        std::cout.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
        if(i == 30) break;
        cpu.Key(6, true);
        runTo(8100 + i * 500);
        cpu.Key(6, false);
    }
}
}

int main(int argc, char** argv) try {
    if(argc == 4) {
        std::string_view model = argv[1];
        Require(model == "neo" || model == "as3000", "unknown model");
        Frames(model == "neo" ? Model::Neo : Model::AS3000, argv[2], argv[3]);
        return 0;
    }
#ifdef ALPHA_UNICORN
    Require(argc == 1, "expected no arguments or MODEL FOLDER SESSION");
    CheckNeoDisplay();
    CheckFlashRewrite();
    CheckInterrupt();
#else
    Require(argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--loop"),
            "expected --loop or MODEL FOLDER SESSION");
    unsigned count = argc == 1 ? 127 : 4000000;
    auto first = std::make_unique<Machine>();
    auto second = std::make_unique<Machine>();
    Prepare(*first, count);
    for(int i = 0; i < 20; ++i) first->Step();
    Prepare(*second, 32);
    for(int i = 0; i < 16; ++i) second->Step();
    Check(*first, count);
    Check(*second, 32);
#endif
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
