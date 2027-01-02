// SPDX-License-Identifier: GPL-3.0-or-later
// Private-ROM integration checks. Only --fixture exports disposable sessions.
#include "files.h"
#include "emulator.h"
#include <algorithm>
#include <iostream>
#include <fstream>
#include <string_view>
#ifdef ALPHA_TCP
#include "socket.h"
#include <chrono>
#include <thread>
#endif

using namespace standalone;

namespace {
void Require(bool ok, const char* label) {
    if(!ok) throw std::runtime_error(label);
}

void Until(Emulator& machine, const char* label, auto ready) {
    auto deadline = machine.Ticks() + 15*32768;
    while(!ready()) {
        Require(machine.Ticks() < deadline, label);
        machine.Run(256);
    }
}

void Tap(Emulator& machine, unsigned key) {
    machine.Key(key, true);
    machine.Run(2458);
    machine.Key(key, false);
    machine.Run(2458);
}

bool Glyphs(const Emulator& machine, const Media& media, std::string_view text,
            int row = 0, int column = 0) {
    auto frame = machine.Frame();
    bool neo = IsNeo(machine.Device());
    unsigned font = 0x4a38e;
    if(neo) {
        switch(IdentifyNeoSystem(media.flash)) {
        case NeoSystem::V32: font = 0x1eef30; break;
        case NeoSystem::V34: font = 0x43228; break;
        case NeoSystem::V37: font = 0x46474; break;
        case NeoSystem::V38SC: font = 0x49a30; break;
        default: break;
        }
    }
    for(size_t i=0; i<text.size(); ++i) {
        unsigned code = text[i];
        for(unsigned y=0; y<(neo ? 16 : 8); ++y) {
            for(unsigned x=0; x<(neo ? 6 : 5); ++x) {
                unsigned bit = neo
                    ? media.flash[font + code*12+y/8*6+x] >> (y%8)
                    : media.font[code*16+y] >> (4-x);
                if(frame[(row*(neo ? 16 : 9)+y)*machine.Width()+(column+i)*6+x] != (bit&1)) return false;
            }
        }
    }
    return true;
}

void CheckEarlierBoot(Model model, const std::filesystem::path& folder, bool manager = false) {
    auto media = ReadMedia(model, folder);
    auto system = IdentifyNeoSystem(media.flash);
    Require(IsNeo(model) && system != NeoSystem::Unknown && system != NeoSystem::V315,
            "Earlier boot test needs a recognized pre-3.15 Neo System");
    Emulator device(media);
    auto dialog = [&](std::string_view text) {
        // The battery dialogs use the stock face in the bottom row.
        for(unsigned column = 0; column + text.size() <= 44; ++column)
            if(Glyphs(device, media, text, 3, column)) return true;
        return false;
    };
    Until(device, "earlier firmware battery dialog", [&] { return dialog("(Y for "); });
    Tap(device, 28);
    Until(device, "earlier firmware restart dialog", [&] { return dialog("Press the enter"); });
    Tap(device, 40);
    Until(device, "earlier firmware editor after restart", [&] {
        Require(!Glyphs(device, media, "Attempting to enter the Updater Mode.", 0, 2),
                "earlier firmware reset into updater");
        auto frame = device.Frame();
        unsigned cursorInk = 0;
        for(unsigned y = 0; y < 64; ++y) {
            auto line = frame.begin() + y*device.Width();
            if(std::find(line + (y < 16 ? 6 : 0), line + device.Width(), 1) != line + device.Width())
                return false;
            if(y < 16) cursorInk += std::count(line,line+6,1);
        }
        return cursorInk != 0;
    });
    Tap(device, 4);
    Tap(device, 5);
    Until(device, "earlier firmware HID typing", [&] { return Glyphs(device, media, "ab"); });
    if(manager) {
        const auto applet = ReadFile(folder / "calculator.os3kapp");
        const auto offset = AppletPosition(model, media.flash, applet);
        if(!NeoUsbDriverMatches(model, media.flash)) {
            const auto original = device.Save();
            bool rejected = false;
            try { device.AddApplet(applet); }
            catch(const std::runtime_error& e) {
                rejected = std::string_view(e.what()).find("different Neo model") != std::string_view::npos;
            }
            Require(rejected && device.Save() == original, "earlier firmware Manager mismatch not rejected");
            std::cout << ModelId(model) << " earlier firmware Manager driver mismatch rejected\n";
        } else {
            device.AddApplet(applet);
            const auto installed = device.Save();
            Require(std::ranges::equal(applet, std::span(installed).subspan(
                        12 + device.Ram().size() + offset, applet.size())),
                    "earlier Manager did not retain Calculator in flash");
            device.AddApplet(applet);
            Require(device.Save() == installed, "earlier Manager duplicate changed storage");
            std::cout << ModelId(model) << " earlier firmware Manager Calculator upload passed\n";
        }
    }
    Emulator reopened(media, device.Save());
    Until(reopened, "earlier firmware reopened document", [&] { return Glyphs(reopened, media, "ab"); });
    std::cout << ModelId(model) << " earlier firmware boot, editor HID and reopen passed\n";
}

void CheckPrinter(Emulator& machine, const Media& media, const Bytes& calculator) {
    // AlphaWord's default PCL job: initialize page and font, write the
    // document and carriage return, eject the page, then reset the printer.
    constexpr std::string_view job =
        "\x1b" "E\x1b&k3G\x1b&s0C\x1b&a08L\x1b&a70M\x1b&l05E\x1b&l3D"
        "\x1b(12Uab\r\x1b&l0H\x1b" "E";
    auto edited = [&] {
        auto ram = machine.Ram();
        return ram[0x5c73] == 12 && ram[0x5c75] == 0 && ram[0x48be] == 15 &&
               Glyphs(machine, media, "ab");
    };
    std::string expected;
    auto matches = [&] {
        return std::ranges::equal(expected, machine.PrinterOutput());
    };
    auto print = [&] {
        Until(machine, "AlphaWord editor ready for Print", edited);
        Tap(machine, 66);
        expected += job;
        Until(machine, "USB print job did not finish", [&] {
            return machine.PrinterOutput().size() >= expected.size() && edited();
        });
        Require(matches(), "Unexpected complete PCL stream");
    };
    machine.AttachPrinter(true);
    print();
    machine.AttachPrinter(false);
    Require(!machine.PrinterAttached() && matches(), "Unplug changed USB print output");
    machine.Run(32768 / 4); // Let the controller and guest observe the unplug.
    machine.AttachPrinter(true);
    print();
    machine.Reset();
    Require(machine.PrinterAttached() && matches(), "Restart lost USB print output");
    print();
    machine.AddApplet(calculator);
    Require(machine.PrinterAttached() && matches(), "Applet installation lost USB print output");
    print();
    std::cout << ModelId(machine.Device()) << " four complete USB PCL jobs passed\n";
}

// Reopen an actual Manager installation. Do not call AddApplet here:
// missing or partially programmed flash must fail the test.
void CheckCalculator(Model model, const std::filesystem::path& folder,
                     const Bytes& saved, Bytes* editor = nullptr) {
    bool neo = IsNeo(model);
    auto media = ReadMedia(model, folder);
    Emulator machine(media, saved);
    auto package = ReadFile(folder / "calculator.os3kapp");
    auto flash = saved.begin() + 12 + machine.Ram().size();
    Require(!package.empty() &&
            std::search(flash, saved.end(), package.begin(), package.end()) != saved.end(),
            "Calculator package missing from saved flash");

    // This fixture starts with AlphaWord File 1 containing exactly 'ab'.
    Until(machine, "AlphaWord after restart", [&] {
        auto ram = machine.Ram();
        return (!neo || (ram[0x5c73] == 12 && ram[0x5c75] == 0 && ram[0x48be] == 15)) &&
               Glyphs(machine, media, "ab");
    });
    // Capture startup after the firmware has rebuilt the applet directory.
    // Keep the unmodified first restart for the cross-emulator test.
    if(editor) *editor = machine.Save();
    // Reinstalling after another cold reopen can reuse the same firmware
    // USB deadline. A duplicate must still complete without changing RAM
    // or flash, rather than timing out while entering USB keyboard mode.
    Emulator reopened(media, machine.Save());
    const auto beforeDuplicate = reopened.Save();
    reopened.AddApplet(package);
    Require(reopened.Save() == beforeDuplicate, "reopened duplicate changed the session");
    Tap(machine, 88); // Applets
    Until(machine, "Calculator menu item", [&] {
        return Glyphs(machine, media, neo ? "Calculator 3.02" : "Calculator 3.01",
                      2, neo ? 4 : 2);
    });
    Tap(machine, 81); // Down
    Until(machine, "Calculator selection", [&] {
        return machine.Ram()[neo ? 0x3ebf : 0x3e2d] == 2;
    });
    Tap(machine, 40); // Return
    Until(machine, "Calculator help", [&] {
        return Glyphs(machine, media, "Calculator", 0, neo ? 13 : 11);
    });
    Tap(machine, 41); // Escape closes first-run help
    Until(machine, "Calculator input", [&] {
        return Glyphs(machine, media, "esc to exit", 3, neo ? 31 : 29);
    });
    for(unsigned key : {30, 31, 32, 45, 33, 34, 40}) Tap(machine, key); // 123-45 Return

    // Check both the paper tape in SRAM and the complete expression on
    // the previous LCD row, clear of the live cursor on the input row.
    constexpr std::string_view result = "123-45 =                  78";
    Until(machine, "Calculator result", [&] {
        auto ram = machine.Ram();
        auto tape = ram.begin() + (neo ? 0x7c520 : 0x3c538);
        return std::equal(result.begin(), result.end(), tape) &&
               Glyphs(machine, media, result, 2, neo ? 2 : 0);
    });
    std::cout << "Calculator package, launch and 123-45 = 78 passed after restart\n";
}

// Start the saved AlphaWord editor and press
// C twice per second for 15 seconds. Include boot and idle time in the run.
void Benchmark(Model model, const std::filesystem::path& folder,
               const std::filesystem::path& session) {
    Emulator machine(ReadMedia(model, folder), ReadFile(session));
    auto runTo = [&](unsigned milliseconds) {
        uint64_t target = uint64_t(milliseconds) * 32768 / 1000;
        if(machine.Ticks() < target) machine.Run(target - machine.Ticks());
    };
    const auto document = machine.Ram().subspan(IsNeo(model) ? 0x1529c : 0x4758);
    auto check = [&](unsigned count) {
        Require(document[0] == 'a' && document[1] == 'b' && document[2+count] == 0xa7 &&
                std::all_of(document.begin()+2, document.begin()+2+count,
                            [](uint8_t c) { return c == 'c'; }), "benchmark document mismatch");
    };
    for(unsigned i=0; i<30; ++i) {
        runTo(8000+i*500);
        check(i);
        machine.Key(6, true);
        runTo(8100+i*500);
        machine.Key(6, false);
    }
    runTo(30000);
    check(30);
    std::cout << "Verified 30 keystrokes\n";
}

void Exercise(Model model, const std::filesystem::path& folder, unsigned port, bool reopen, bool install,
              bool fixture, bool bootFrames = false, bool printer = false, bool flashBoundary = false) {
    auto media = ReadMedia(model, folder);
    Bytes boundaryApplet;
    if(flashBoundary) {
        boundaryApplet = ReadFile(folder / "calculator.os3kapp");
        Require(boundaryApplet.size() >= 0x88, "incomplete boundary fixture package");
        auto padding = boundaryApplet;
        // Reserve the existing directory up to the last contiguous slot. The
        // real Manager must program the unmodified Calculator into that slot.
        padding[20] = 0x7f;
        padding[21] = 0xfe;
        size_t start = AppletPosition(model, media.flash, padding);
        size_t end = AppletWritableEnd(model, media.flash) - boundaryApplet.size();
        Require(end >= start + padding.size(), "not enough room for boundary fixture padding");
        padding.resize(end - start, 255);
        for(unsigned i = 0; i < 4; ++i) padding[4+i] = padding.size() >> (24-8*i);
        std::copy(boundaryApplet.end()-4, boundaryApplet.end(), padding.end()-4);
        std::copy(padding.begin(), padding.end(), media.flash.begin()+start);
    }
    Emulator device(media);
    bool neo = IsNeo(model);
    size_t document = neo ? 0x1529c : 0x4758;
    auto capture = [&](Emulator& current) {
        if(!bootFrames) return;
        // A prefix match can occur while the firmware is still painting.
        // Require three complete, unchanged frames before comparison.
        auto pixels = current.Frame();
        unsigned same = 1;
        auto limit = current.Ticks() + 32768;
        while(same < 3) {
            Require(current.Ticks() < limit, "unstable display");
            current.Run(256);
            auto next = current.Frame();
            same = next == pixels ? same + 1 : 1;
            pixels.swap(next);
        }
        std::cout.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
    };
    auto cursor = [&](int x, int y, int mode) {
        auto ram = device.Ram();
        return ram[0x5c72]==0 && ram[0x5c73]==x && ram[0x5c74]==0 &&
               ram[0x5c75]==y && ram[0x48be]==mode;
    };
    Until(device, "battery question", [&] {
        return neo ? cursor(138,48,12) : Glyphs(device, media, "(Y for ", 3);
    });
    capture(device);
    Tap(device, 28);
    Until(device, "restart question", [&] {
        return neo ? cursor(210,48,12) : Glyphs(device, media, "Press the enter ke", 3);
    });
    capture(device);
    Tap(device, 40);
    if(!neo) {
        Until(device, "AlphaWord splash", [&] { return Glyphs(device, media, "Al"); });
        capture(device);
    }
    Until(device, "blank editor", [&] {
        if(neo) return cursor(0,0,15);
        auto frame = device.Frame();
        return device.Ram()[document]==0xa7 && std::count(frame.begin(), frame.end(), 1)==40;
    });
    if(neo) {
        Require(be32(device.Ram().data() + 0xe8e) == 0x400000 + AppletCeiling(model, media.flash),
                "native applet ceiling disagrees with SmallROM profile");
    }
    capture(device);
    Tap(device, 4);
    Until(device, "first letter", [&] {
        return device.Ram()[document]=='a' && (!neo || cursor(6,0,15)) && Glyphs(device, media, "a");
    });
    capture(device);
    auto saved = device.Save();
    Emulator restored(media, saved);
    saved.back() ^= 1;
    bool rejected = false;
    try { Emulator corrupt(media, saved); }
    catch(const std::runtime_error&) { rejected = true; }
    Require(rejected, "corrupt session accepted");
    Until(restored, "reopened document", [&] {
        return restored.Ram()[document]=='a' && Glyphs(restored, media, "a");
    });
    capture(restored);
    Tap(restored, 5);
    Until(restored, "continued typing", [&] {
        auto ram = restored.Ram();
        return ram[document]=='a' && ram[document+1]=='b' && Glyphs(restored, media, "ab");
    });
    if(bootFrames) {
        capture(restored);
        if(!NeoUsbDriverMatches(model, media.flash)) {
            auto savedSession = restored.Save();
            bool rejected = false;
            try { restored.AttachPrinter(true); }
            catch(const std::runtime_error& e) {
                rejected = std::string_view(e.what()).find("different Neo model") != std::string_view::npos;
            }
            Require(rejected && restored.Save() == savedSession, "mismatched USB driver accepted");
        }
        return;
    }
    auto calculator = folder / "calculator.os3kapp";
    if(flashBoundary) {
        auto original = restored.Save();
        size_t end = AppletWritableEnd(model, media.flash);
        size_t lastSlot = end - boundaryApplet.size();
        Require(AppletPosition(model, media.flash, boundaryApplet) == lastSlot,
                "incorrect boundary fixture placement");
        auto oversized = boundaryApplet;
        oversized.insert(oversized.end()-4, 2, 0xff);
        for(unsigned i = 0; i < 4; ++i) oversized[4+i] = oversized.size() >> (24-8*i);
        bool rejected = false;
        try { restored.AddApplet(oversized); }
        catch(const std::runtime_error&) { rejected = true; }
        Require(rejected && restored.Save() == original, "oversized install changed the session");
        restored.AddApplet(boundaryApplet);
        auto installed = restored.Save();
        size_t flash = 12 + restored.Ram().size();
        Require(std::equal(boundaryApplet.begin(), boundaryApplet.end(), installed.begin()+flash+lastSlot) &&
                std::equal(original.begin()+flash+end, original.end(), installed.begin()+flash+end),
                "boundary upload placement or protected flash mismatch");
        CheckCalculator(model, folder, installed);
        std::cout << ModelId(model) << " Manager final contiguous slot passed\n";
        return;
    }
    if(printer) {
        Require(neo, "USB printer acceptance requires Neo or Neo2");
        CheckPrinter(restored, media, ReadFile(calculator));
        return;
    }
    if(fixture) {
        // The replay and benchmark runners use a fresh temporary directory.
        auto original = restored.Save();
        restored.AddApplet(ReadFile(calculator));
        auto saved = restored.Save();
        Bytes editor;
        CheckCalculator(model, folder, saved, &editor);
        Require(std::filesystem::create_directory("fixture"), "fixture already exists");
        auto write = [](const char* name, const Bytes& bytes) {
            std::ofstream output(std::filesystem::path("fixture") / name, std::ios::binary);
            output.exceptions(std::ios::failbit | std::ios::badbit);
            output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            output.close();
        };
        write("original", original);
        write("session", saved);
        write("editor", editor);
        return;
    }
    if(!port && std::filesystem::exists(calculator)) {
        auto applet = ReadFile(calculator);
        auto original = restored.Save();
        bool cancelled = false;
        try {
            restored.AddApplet(applet, [&](size_t done, size_t) {
                // Abort only after the firmware has programmed a block.
                cancelled = done > 0;
                return !cancelled;
            });
            throw std::logic_error("cancellation ignored");
        } catch(const std::runtime_error&) {
            if(!cancelled) throw;
            Require(restored.Save() == original, "cancelled install changed the session");
        }
        restored.AddApplet(applet);
        auto installed = restored.Save();
        if(model == Model::Neo && AppletCeiling(model, media.flash) == 0x1f0000) {
            auto tail = 12 + RamSize(model) + 0x1f0000;
            Require(std::equal(original.begin() + tail, original.end(), installed.begin() + tail),
                    "Manager changed reserved flash tail");
        }
        auto first = installed.begin() + 12 + restored.Ram().size();
        Require(std::search(first, installed.end(), applet.begin(), applet.end()) != installed.end(),
                "calculator missing from saved flash");
        CheckCalculator(model, folder, installed);
        restored.AddApplet(applet);
        Require(restored.Save() == installed, "duplicate installation changed the session");

        // Recreate an ASM1 session written by the former flash-only loader.
        // Keep the original directory in RAM and repair from the same package.
        auto flash = original.end() - media.flash.size();
        auto offset = AppletPosition(model, media.flash, applet);
        std::copy(applet.begin(), applet.end(), flash+offset);
        uint32_t checksum = 2166136261u;
        for(size_t i = 12; i < original.size(); ++i)
            checksum = (checksum ^ original[i]) * 16777619u;
        for(int i = 0; i < 4; ++i) original[8+i] = checksum >> (24-i*8);
        Emulator legacy(media, original);
        legacy.AddApplet(applet);
        CheckCalculator(model, folder, legacy.Save());
        Emulator updated(media, installed);
        Until(updated, "reopen after applet installation", [&] {
            return updated.Ram()[document+1]=='b' && Glyphs(updated, media, "ab");
        });
        std::cout << "Calculator installed and document reopened" << std::endl;
    }
    std::cout << ModelId(model) << " boot, editor, session and resume passed" << std::endl;
#ifdef ALPHA_TCP
    if(port) {
        UsbSocket usb;
        auto serve = [&] {
            usb.Open(restored, port);
            std::cout << "Ready" << std::endl;
            using namespace std::chrono;
            auto start = steady_clock::now();
            auto next = start;
            bool connected = false;
            bool keyboard = false;
            // System 3.15 accepts HID requests during its initial USB wait.
            // At $41cbbe it arms a 300-second deadline, then hands control
            // back to the applet. Switching modes earlier can split a block.
            auto deadline = [&] {
                auto ram = restored.Ram();
                return (unsigned(ram[0x4356]) << 24) | (ram[0x4357] << 16) |
                       (ram[0x4358] << 8) | ram[0x4359];
            };
            const unsigned initialDeadline = deadline();
            bool configured = false;
            while(steady_clock::now()-start < seconds(180)) {
                usb.Poll(restored);
                if(usb.Connected()) connected = true;
                else if(connected) return;
                restored.Run(64);
                if(neo && (restored.Ram()[0x13d02] & 0x80)) configured = true;
                if(!keyboard && (neo ? configured && deadline() != initialDeadline :
                                 Glyphs(restored, media, "Attached to PC"))) {
                    keyboard = true;
                    std::cout << "Keyboard mode" << std::endl;
                }
                next += microseconds(1953);
                std::this_thread::sleep_until(next);
            }
            throw std::runtime_error("USB peer timeout");
        };
        serve();
        if(install) {
            usb.Close(restored);
            CheckCalculator(model, folder, restored.Save());
        } else if(reopen) {
            usb.Close(restored);
            restored.Reset();
            Until(restored, "transferred document after restart", [&] {
                return Glyphs(restored, media, "Transfer test");
            });
            std::cout << "Reopened transferred document" << std::endl;
            serve();
        }
    }
#endif
}
}

int main(int argc, char** argv) try {
    bool install = argc == 5 && std::string_view(argv[4]) == "--install-calculator";
    bool reopen = argc == 5 && std::string_view(argv[4]) == "--reopen";
    bool calculator = argc == 5 && std::string_view(argv[3]) == "--calculator";
    bool benchmark = argc == 5 && std::string_view(argv[3]) == "--benchmark";
    Require(argc==3 || argc==4 || install || reopen || calculator || benchmark,
            "usage: acceptance Neo|Neo2|3000 DIR [--earlier-boot | --earlier-manager | --flash-boundary | --printer | "
            "--boot-frames | --fixture | PORT [--reopen|--install-calculator] | "
            "--calculator SESSION | --benchmark SESSION]");
    auto device = ParseModel(argv[1]);
    if(argc == 4 && std::string_view(argv[3]) == "--earlier-boot") {
        CheckEarlierBoot(device, argv[2]);
        return 0;
    }
    if(argc == 4 && std::string_view(argv[3]) == "--earlier-manager") {
        CheckEarlierBoot(device, argv[2], true);
        return 0;
    }
    if(argc == 4 && std::string_view(argv[3]) == "--flash-boundary") {
        Exercise(device, argv[2], 0, false, false, false, false, false, true);
        return 0;
    }
    if(argc == 4 && std::string_view(argv[3]) == "--printer") {
        Exercise(device, argv[2], 0, false, false, false, false, true);
        return 0;
    }
    if(argc == 4 && std::string_view(argv[3]) == "--boot-frames") {
        Exercise(device, argv[2], 0, false, false, false, true);
        return 0;
    }
    if(argc == 4 && (std::string_view(argv[3]) == "--fixture" ||
                     std::string_view(argv[3]) == "--mame-fixture")) {
        Exercise(device, argv[2], 0, false, false, true);
        return 0;
    }
    if(benchmark) {
        Benchmark(device, argv[2], argv[4]);
        return 0;
    }
    if(calculator) {
        CheckCalculator(device, argv[2], ReadFile(argv[4]));
        return 0;
    }
#ifndef ALPHA_TCP
    Require(argc==3, "build with ALPHA_TCP for TCP");
#endif
    Exercise(device, argv[2], argc>=4 ? std::stoul(argv[3]) : 0, reopen, install, false);
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
