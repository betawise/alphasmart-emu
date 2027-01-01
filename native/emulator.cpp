// SPDX-License-Identifier: GPL-3.0-or-later
#include "emulator.h"
#include "machine.h"
#include "manager.h"
#include <cstring>

namespace standalone {
namespace {
void Put(Bytes& data, uint32_t word) {
    for(int shift = 24; shift >= 0; shift -= 8) data.push_back(word >> shift);
}

uint32_t Checksum(std::span<const uint8_t> data) {
    uint32_t result = 2166136261u;
    for(auto b : data) result = (result ^ b) * 16777619u;
    return result;
}

// Battery-backed state only. CPU, cable and transient device state start fresh.
Storage Decode(const Media& media, const Bytes& data) {
    size_t ram = RamSize(media.model);
    if(data.size() != 12 + ram + media.flash.size() ||
       std::memcmp(data.data(), "ASM1", 4) ||
       be32(data.data()+4) != media.identity ||
       be32(data.data()+8) != Checksum(std::span(data).subspan(12))) {
        throw std::runtime_error("Damaged session or firmware mismatch");
    }
    auto split = data.begin() + 12 + ram;
    return {{split, data.end()}, {data.begin()+12, split}};
}
}

struct Emulator::State {
    Machine cpu;
    const uint32_t identity;
    explicit State(const Media& media, const Bytes& session) : identity(media.identity) {
        if(media.flash.size() != FlashSize(media.model) ||
           (media.model == Model::AS3000 && media.font.size() != 4096))
            throw std::runtime_error("Wrong media geometry");
        if(session.empty()) {
            cpu.board.Load(media);
        } else {
            auto storage = Decode(media, session);
            cpu.board.Load(media, &storage);
        }
        cpu.Start();
    }
};

Emulator::Emulator(const Media& media, const Bytes& session)
    : state(std::make_unique<State>(media, session)) {}
Emulator::~Emulator() = default;

Model Emulator::Device() const { return state->cpu.board.model; }
unsigned Emulator::Width() const { return state->cpu.board.classic ? 240 : 264; }
unsigned Emulator::Height() const { return state->cpu.board.classic ? 36 : 65; }
uint64_t Emulator::Ticks() const { return state->cpu.board.ticks; }

void Emulator::Run(unsigned ticks) {
    auto end = Ticks() + ticks;
    state->cpu.RunUntil(end);
}

void Emulator::Key(unsigned usage, bool down) { state->cpu.board.Key(usage, down); }

void Emulator::ReleaseKeys() {
    auto& b = state->cpu.board;
    b.keys.rows.fill(255);
    b.UpdateKeys(true);
}

Bytes Emulator::Save() const {
    const auto& b = state->cpu.board;
    Bytes result{'A','S','M','1'};
    result.reserve(12 + b.ram.size() + b.flash.size());
    Put(result, state->identity);
    Put(result, 0);
    result.insert(result.end(), b.ram.begin(), b.ram.end());
    result.insert(result.end(), b.flash.begin(), b.flash.end());
    auto hash = Checksum(std::span(result).subspan(12));
    for(int i = 0; i < 4; ++i) result[8+i] = hash >> (24-i*8);
    return result;
}

void Emulator::Reset() {
    auto& b = state->cpu.board;
    Media media{Device(), b.flash, b.ez.font, state->identity};
    auto replacement = std::make_unique<State>(media, Save());
    replacement->cpu.board.usb.printer = std::move(b.usb.printer);
    replacement->cpu.board.usb.printer.ResetBus();
    state = std::move(replacement);
}

void Emulator::AddApplet(const Bytes& applet, const Progress& progress) {
    if(applet.size() < 0x84 + 4) throw std::runtime_error("Incomplete SmartApplet header");
    auto& board = state->cpu.board;
    if(!NeoUsbDriverMatches(Device(), board.flash))
        throw std::runtime_error("Loaded SmallROM selects a USB driver for a different Neo model");
    if(IsNeo(Device()) && IdentifyNeoSystem(board.flash) != NeoSystem::V315)
        throw std::runtime_error("Manager installation requires Neo System 3.15");
    // Validate the package and directory without touching the live session.
    auto pos = AppletPosition(Device(), board.flash, applet);
    Media media{Device(), board.flash, board.ez.font, state->identity};
    Emulator trial(media, Save());
    if(!InstallWithManager(trial.state->cpu, applet, progress)) return;
    auto& installed = trial.state->cpu.board.flash;
    if(!std::equal(applet.begin(), applet.end(), installed.begin()+pos))
        throw std::runtime_error("Manager did not program the complete applet");
    trial.Reset();
    trial.state->cpu.board.usb.printer = std::move(board.usb.printer);
    trial.state->cpu.board.usb.printer.ResetBus();
    state.swap(trial.state);
}

std::span<const uint8_t> Emulator::Ram() const { return state->cpu.board.ram; }

Bytes Emulator::Frame() const {
    const auto& b = state->cpu.board;
    Bytes pixels(Width() * Height());
    if(!b.classic) {
        for(int y = 0; y < 65; ++y) {
            for(int x = 0; x < 264; ++x) {
                pixels[y*264 + x] = b.lcd[x / 132].Pixel(x % 132, y);
            }
        }
    } else {
        for(int row = 0; row < 4; ++row) {
            const auto& lcd = b.ez.lcd[row/2];
            if(!lcd.enabled) continue;
            for(int col = 0; col < 40; ++col) {
                int address = (row%2)*64 + (col + lcd.shift)%40;
                int code = lcd.text[address];
                for(int y = 0; y < 8; ++y) {
                    auto bits = code < 16 ? lcd.custom[(code%8)*8+y] : b.ez.font[code*16+y];
                    if(!lcd.graphics && address == lcd.address &&
                       ((lcd.cursor && y == 7) || (lcd.blink && (Ticks() & 16384)))) bits = 31;
                    for(int x = 0; x < 5; ++x)
                        pixels[(row*9+y)*240 + col*6+x] = (bits >> (4-x)) & 1;
                }
            }
        }
    }
    return pixels;
}

Board& Emulator::Hardware() { return state->cpu.board; }
void Emulator::Disconnect() { Hardware().Disconnect(); }
void Emulator::AttachPrinter(bool attached) {
    if(!IsNeo(Device())) throw std::runtime_error("USB printing requires Neo or Neo2");
    auto& board = Hardware();
    if(attached && !NeoUsbDriverMatches(Device(), board.flash))
        throw std::runtime_error("Loaded SmallROM selects a USB driver for a different Neo model");
    board.usb.AttachPrinter(attached);
}
bool Emulator::PrinterAttached() const {
    return state->cpu.board.usb.printer.Attached();
}
std::span<const uint8_t> Emulator::PrinterOutput() const {
    return state->cpu.board.usb.printer.Output();
}

void Board::Disconnect() {
    auto& b = *this;
    if(b.classic) b.ez.d11.vbus = false;
    else b.usb.upstream(2, 0, 0, 0, nullptr, nullptr, 0);
    b.vz.set_pending(0x100000, false);
}

// Protocols follow neo_usb_link.h and alphasmart_usb_socket.h in MAME.
size_t Emulator::Packet(std::span<const uint8_t> request, Bytes& response) {
    return Hardware().Packet(request, response);
}

size_t Board::Packet(std::span<const uint8_t> request, Bytes& response) {
    auto& b = *this;
    auto p = request.data();
    response.clear();
    if(!b.classic) {
        if(request.size() < 16) return 0;
        unsigned n = p[10] | (p[11] << 8);
        if(std::memcmp(p, "DUSB\1", 5) || n > 1023) throw std::runtime_error("Bad DUSB frame");
        unsigned op = p[5];
        unsigned size = 16 + ((op == 7 || op == 8 || op == 0x22 || op == 0x24) ? n : 0);
        if(request.size() < size) return 0;
        response.resize(16 + 1024);
        std::copy_n(p, 16, response.begin());
        auto reply = b.usb.upstream(op, p[6], p[7], p[8], p+16, response.data()+16, n);
        response[5] |= 128;
        response[9] = uint8_t(reply.status);
        response[10] = reply.size;
        response[11] = reply.size >> 8;
        bool input = op == 9 || op == 16 || op == 32 || op == 33 || op == 35;
        response.resize(16 + (input && reply.status == neo_usb::handshake::ack ? reply.size : 0));
        return size;
    }
    if(request.size() < 20) return 0;
    unsigned length = be32(p+16);
    if(std::memcmp(p, "D11P", 4) || length > 8) throw std::runtime_error("Bad D11P frame");
    if(request.size() < 20 + length) return 0;
    auto& chip = b.ez.d11;
    unsigned op = be32(p+8), endpoint = be32(p+12), status = 0, count = 0;
    uint8_t data[8]{};
    std::copy_n(p+20, length, data);
    switch(op) {
    case 0:
        data[0] = chip.vbus;
        data[1] = chip.connected();
        data[2] = chip.enable;
        data[3] = chip.address;
        count = 4;
        break;
    case 1: chip.cable_attach(); [[fallthrough]];
    case 2: chip.reset(true); break;
    case 3: case 4: case 5:
        count = op == 5 ? 8 : length;
        status = chip.packet(endpoint, op == 5, op == 3, data, count);
        if(op != 5 || status) count = 0;
        break;
    case 6: chip.vbus = false; break;
    case 7: chip.cable_attach(); break;
    default: status = 3;
    }
    response.insert(response.end(), p, p+8);
    Put(response, status);
    Put(response, endpoint);
    Put(response, count);
    response.insert(response.end(), data, data+count);
    return 20 + length;
}
}
