// SPDX-License-Identifier: GPL-3.0-or-later
// Browser adapter: use the same board, media and battery-backed storage as desktop.
#include "emulator.h"
#include "files.h"
#include <emscripten.h>
#include <algorithm>
#include <fstream>
#include <memory>

namespace {
using namespace standalone;
std::unique_ptr<Emulator> machine;
Bytes frame;
std::string error;

void Write(const char* path, std::span<const uint8_t> bytes) {
    std::ofstream file(path, std::ios::binary);
    if(!file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()))
        throw std::runtime_error("Could not checkpoint session");
}

void Put(Bytes& bytes, uint32_t value) {
    for(int shift = 24; shift >= 0; shift -= 8) bytes.push_back(value >> shift);
}

// Import the former browser's MAME NVRAM layout without modifying its backup.
Bytes Session(const Media& media, Bytes ram, const Bytes& flash) {
    bool classic = media.model == Model::AS3000;
    if(ram.size() != (classic ? 0x40000 : 0x80000) || flash.size() != media.flash.size())
        throw std::runtime_error("Wrong browser session geometry");
    if(classic)
        for(size_t i = 0; i < ram.size(); i += 2) std::swap(ram[i], ram[i+1]);
    uint32_t checksum = 2166136261u;
    for(auto b : ram) checksum = (checksum ^ b) * 16777619u;
    for(auto b : flash) checksum = (checksum ^ b) * 16777619u;
    Bytes result{'A', 'S', 'M', '1'};
    Put(result, media.identity);
    Put(result, checksum);
    result.insert(result.end(), ram.begin(), ram.end());
    result.insert(result.end(), flash.begin(), flash.end());
    return result;
}

template<class Action> int Guard(Action action) {
    try {
        action();
        error.clear();
        return 1;
    } catch(const std::exception& e) {
        error = e.what();
        return 0;
    }
}
}

extern "C" {
EMSCRIPTEN_KEEPALIVE const char* alpha_error() { return error.c_str(); }

EMSCRIPTEN_KEEPALIVE int alpha_start(int id, int saved, int suppliedFlash) {
    return Guard([&] {
        if(id < 0 || id > 2) throw std::runtime_error("Unknown model");
        auto model = static_cast<Model>(id);
        bool classic = !IsNeo(model);
        auto media = Assemble(model, ReadFile("/small"), ReadFile("/system"), {},
                              classic ? ReadFile("/font") : Bytes{});
        Bytes session;
        if(saved) {
            session = Session(media, ReadFile("/ram"), ReadFile("/flash"));
        } else {
            if(suppliedFlash) {
                auto flash = ReadFile("/flash");
                if(flash.size() != media.flash.size()) throw std::runtime_error("Wrong flash geometry");
                media.flash = std::move(flash);
            }
            std::ifstream input("/applets", std::ios::binary);
            if(input) {
                auto bundle = ReadFile("/applets");
                for(size_t offset = 0; offset < bundle.size();) {
                    if(bundle.size() - offset < 8) throw std::runtime_error("Truncated applet bundle");
                    size_t size = be32(bundle.data() + offset + 4);
                    if(size < 26 || size > bundle.size() - offset)
                        throw std::runtime_error("Invalid applet bundle size");
                    Bytes applet(bundle.begin() + offset, bundle.begin() + offset + size);
                    auto position = AppletPosition(model, media.flash, applet);
                    std::copy(applet.begin(), applet.end(), media.flash.begin() + position);
                    offset += size;
                }
            }
        }
        // Identity describes the firmware, not the startup applet selection.
        machine = std::make_unique<Emulator>(media, session);
        if(saved) {
            std::ifstream input("/applets", std::ios::binary);
            if(input) machine->AddApplet(ReadFile("/applets"));
        }
        frame = machine->Frame();
    });
}

EMSCRIPTEN_KEEPALIVE int alpha_run(unsigned ticks) {
    return Guard([&] { machine->Run(ticks); });
}
EMSCRIPTEN_KEEPALIVE void alpha_key(unsigned usage, int down) { machine->Key(usage, down); }
EMSCRIPTEN_KEEPALIVE void alpha_release() { machine->ReleaseKeys(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* alpha_frame() {
    frame = machine->Frame();
    return frame.data();
}
EMSCRIPTEN_KEEPALIVE unsigned alpha_width() { return machine->Width(); }
EMSCRIPTEN_KEEPALIVE unsigned alpha_height() { return machine->Height(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* alpha_ram() { return machine->Ram().data(); }
EMSCRIPTEN_KEEPALIVE int alpha_attach_printer(int attached) {
    return Guard([&] { machine->AttachPrinter(attached); });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* alpha_printer_data() {
    return machine->PrinterOutput().data();
}
EMSCRIPTEN_KEEPALIVE unsigned alpha_printer_size() {
    return machine->PrinterOutput().size();
}
EMSCRIPTEN_KEEPALIVE int alpha_checkpoint() {
    return Guard([&] {
        auto storage = machine->Save();
        size_t size = RamSize(machine->Device());
        Bytes ram(storage.begin() + 12, storage.begin() + 12 + size);
        if(machine->Device() == Model::AS3000)
            for(size_t i = 0; i < ram.size(); i += 2) std::swap(ram[i], ram[i+1]);
        Write("/ram", ram);
        Write("/flash", std::span(storage).subspan(12 + size));
    });
}
}
