// SPDX-License-Identifier: GPL-3.0-or-later
// In-process USB host for the desktop's Install SmartApplet command.
// The firmware owns flash programming, the applet directory and file allocation.
#include "machine.h"
#include "manager.h"
#include <numeric>
#include <span>
#include <string_view>

namespace standalone {
namespace {
using Block = std::span<const u8>;
constexpr unsigned ManagerBlock = 1024;
constexpr unsigned ManagerPacket = 8;
constexpr unsigned UsbFrame = (Crystal + 999) / 1000;

struct NeoManagerState {
    unsigned deadline, mode;
};

NeoManagerState ManagerState(const Bytes& flash) {
    // The stock USB keyboard handoff writes its deadline and configuration
    // flag in different RAM locations in these identified System builds.
    switch(IdentifyNeoSystem(flash)) {
    case NeoSystem::V32: return {0x4276, 0x595e};
    case NeoSystem::V34: return {0x428a, 0x7d0c};
    case NeoSystem::V37: return {0x428a, 0xf522};
    case NeoSystem::V38SC: return {0x4300, 0x137fe};
    case NeoSystem::V315: return {0x4356, 0x13d02};
    default: throw std::runtime_error("Manager USB state is unknown for this Neo System");
    }
}

class Manager {
    Machine& cpu;
    Board& board;
    u8 address = 0;
    unsigned input = 0, output = 0;

    void Run(unsigned ticks) {
        auto end = board.ticks + ticks;
        cpu.RunUntil(end);
    }

    void Wait(const char* event, auto ready) {
        auto deadline = board.ticks + 15 * Crystal;
        while(!ready()) {
            if(board.ticks >= deadline) throw std::runtime_error(event);
            Run(UsbFrame);
        }
    }

    bool Connected() const {
        if(board.classic) return board.ez.d11.connected();
        u8 state[8]{};
        board.usb.upstream(0x10, 0, 0, 0, nullptr, state, sizeof(state));
        return state[1];
    }

    enum class Transfer : u8 { Setup = 7, Out = 8, In = 9 };

    Bytes Packet(Transfer type, unsigned endpoint, Block payload = {}) {
        const bool in = type == Transfer::In;
        Bytes data(in ? (board.classic ? 8 : 64) : payload.size());
        std::copy(payload.begin(), payload.end(), data.begin());
        Wait("Manager USB packet timed out", [&] {
            Run(UsbFrame);
            unsigned size = data.size();
            unsigned status;
            if(board.classic) {
                status = board.ez.d11.packet(endpoint, in, type == Transfer::Setup,
                                             data.data(), size);
            } else {
                auto result = board.usb.upstream(u8(type), address, endpoint, 0,
                                                 payload.data(), data.data(), size);
                status = unsigned(result.status);
                size = result.size;
            }
            if(status == 1) return false; // NAK leaves the transaction unconsumed.
            if(status) throw std::runtime_error("Manager USB transaction rejected");
            if(in) data.resize(size);
            return true;
        });
        return data;
    }

    Bytes Control(u8 kind, u8 request, u16 value, u16 index = 0,
                  u16 length = 0, Block payload = {}) {
        // Let the D11 I2C handler retire the previous control transfer.
        if(board.classic) Run(3 * UsbFrame);
        const u8 setup[] = {kind, request, u8(value), u8(value >> 8),
                            u8(index), u8(index >> 8), u8(length), u8(length >> 8)};
        Packet(Transfer::Setup, 0, setup);
        Bytes result;
        if(kind & 128) {
            while(result.size() < length) {
                auto part = Packet(Transfer::In, 0);
                result.insert(result.end(), part.begin(), part.end());
                if(part.size() < (board.classic ? 8 : 64)) break;
            }
            Packet(Transfer::Out, 0);
            if(result.size() != length) throw std::runtime_error("Short USB descriptor");
        } else {
            if(!payload.empty()) Packet(Transfer::Out, 0, payload);
            Packet(Transfer::In, 0);
        }
        return result;
    }

    void Enumerate(u8 product) {
        Wait("Open AlphaWord before installing an applet", [&] { return Connected(); });
        Run(100 * UsbFrame); // USB connection debounce
        address = 0;
        if(board.classic) {
            board.ez.d11.reset(true);
            Wait("D11 bus reset timed out", [&] { return board.ez.d11.address & 0x80; });
        } else {
            board.usb.upstream(3, 0, 0, 0, nullptr, nullptr, 0);
        }
        Run(20 * UsbFrame); // bus reset recovery
        Control(0, 5, 1);
        address = 1;
        auto device = Control(0x80, 6, 0x100, 0, 18);
        if(device[8] != 0x1e || device[9] != 8 || device[10] != product || device[11] != 0xbd)
            throw std::runtime_error("Unexpected AlphaSmart USB identity");
        auto header = Control(0x80, 6, 0x200, 0, 9);
        auto config = Control(0x80, 6, 0x200, 0, header[2] | (header[3] << 8));
        for(size_t pos = 0; pos < config.size(); pos += config[pos]) {
            auto length = config[pos];
            if(length < 2 || length > config.size() - pos)
                throw std::runtime_error("Invalid USB configuration");
            if(length >= 7 && config[pos+1] == 5 && (config[pos+3] & 3) == 2) {
                auto ep = config[pos+2];
                (ep & 128 ? input : output) = ep & 15;
            }
        }
        Control(0, 9, header[5]);
    }

    void Write(Block data) {
        while(!data.empty()) {
            auto packet = data.first(std::min<size_t>(ManagerPacket, data.size()));
            Packet(Transfer::Out, output, packet);
            data = data.subspan(packet.size());
        }
    }

    Bytes Read() { return Packet(Transfer::In, input); }

    void SelectSystem() {
        const u8 hello[] = {1};
        Write(hello);
        if(Read() != Bytes{2, u8(board.classic ? 0x20 : 0x30)})
            throw std::runtime_error("Manager handshake failed");
        Write(Bytes{'?', 0xff, 0, 'r', 'e', 's', 'e', 't'});
        Write(Bytes{'?', 'S', 'w', 't', 'c', 'h', 0, 0});
        if(Read() != Bytes{'S','w','i','t','c','h','e','d'})
            throw std::runtime_error("Manager could not select System");
    }

    // A previous desktop build could append a package without registering
    // it. Only the firmware catalog establishes whether an ID is installed.
    bool Registered(Block applet) {
        constexpr unsigned headerSize = 0x84;
        constexpr unsigned batch = 7;
        for(unsigned start = 0; start < 256; start += batch) {
            auto reply = Command(4, 0x44, start, batch);
            auto size = be32(reply.data()+1);
            if(size > batch*headerSize || size % headerSize)
                throw std::runtime_error("Invalid Manager catalog length");
            Bytes headers;
            while(headers.size() < size) {
                auto part = Read();
                if(part.empty() || part.size() > size - headers.size())
                    throw std::runtime_error("Incomplete Manager catalog");
                headers.insert(headers.end(), part.begin(), part.end());
            }
            if(u16(std::accumulate(headers.begin(), headers.end(), 0u)) !=
               (reply[5]*256 + reply[6]))
                throw std::runtime_error("Manager catalog checksum failed");
            for(unsigned offset = 0; offset < size; offset += headerSize) {
                auto header = headers.data()+offset;
                if(header[20] == applet[20] && header[21] == applet[21]) return true;
            }
            if(size < batch*headerSize) return false;
        }
        throw std::runtime_error("Invalid Manager catalog");
    }

    Bytes Reply(u8 expected) {
        auto result = Read();
        if(result.size() != ManagerPacket || result[0] != expected ||
           u8(std::accumulate(result.begin(), result.end()-1, 0u)) != result.back())
            throw std::runtime_error("Invalid Manager reply for " + std::to_string(expected));
        return result;
    }

    Bytes Command(u8 command, u8 expected, u32 first = 0, u16 second = 0) {
        Bytes message{command, u8(first >> 24), u8(first >> 16), u8(first >> 8),
                      u8(first), u8(second >> 8), u8(second), 0};
        message.back() = std::accumulate(message.begin(), message.end(), 0u);
        Write(message);
        return Reply(expected);
    }

public:
    explicit Manager(Machine& machine) : cpu(machine), board(machine.board) {}

    bool Install(Block applet, const Emulator::Progress& progress) {
        const uint64_t ram = uint64_t(be32(applet.data()+8)) + be32(applet.data()+0x80);
        if(ram > board.ram.size()) throw std::runtime_error("Applet requires too much RAM");
        const auto usb = board.classic ? NeoManagerState{} : ManagerState(board.flash);
        Wait("Firmware did not reach idle", [&] { return cpu.isStopped(); });
        if(board.classic) {
            board.ez.d11.cable_attach();
            board.ez.d11.reset(true);
        } else {
            // Installation runs on a disposable trial machine. Invalidate
            // only its USB timeout so a fresh firmware write is observable:
            // reopening can arm the same absolute deadline as the saved one.
            // Failed or duplicate installs discard the trial, preserving
            // the live session.
            std::fill_n(board.ram.begin() + usb.deadline, 4, 0xff);
            board.usb.upstream(1, 0, 0, 0, nullptr, nullptr, 0);
        }
        Enumerate(4);
        Wait("Firmware did not enter USB keyboard mode", [&] {
            if(!board.classic)
                return (board.ram[usb.mode] & 0x80) &&
                       be32(board.ram.data() + usb.deadline) != 0xffffffff;
            constexpr std::string_view attached = "Attached to PC";
            return std::equal(attached.begin(), attached.end(), board.ez.lcd[0].text.begin());
        });
        for(u8 report = 0xe0; report <= 0xe4; ++report)
            Control(0x20, 9, 0x200, 1, 1, Block(&report, 1));
        Wait("Manager mode switch failed", [&] { return !Connected(); });
        Enumerate(1);
        if(!input || !output) throw std::runtime_error("Manager endpoints missing");
        SelectSystem();
        if(Registered(applet)) return false;
        auto space = Command(0x1a, 0x58);
        if(applet.size() > be32(space.data()+1) || ram > unsigned((space[5]*256 + space[6])*256))
            throw std::runtime_error("Not enough free applet space");
        // The high byte of the length field carries RAM bits 16..23.
        Command(6, 0x46, applet.size() | ((ram & 0xff0000) << 8), ram);
        const auto total = applet.size();
        while(!applet.empty()) {
            if(progress && !progress(total-applet.size(), total))
                throw std::runtime_error("Installation cancelled. Session unchanged.");
            auto block = applet.first(std::min<size_t>(ManagerBlock, applet.size()));
            Command(2, 0x42, block.size(), std::accumulate(block.begin(), block.end(), 0u));
            Write(block);
            Reply(0x43);
            Command(0x0b, 0x47);
            applet = applet.subspan(block.size());
        }
        Command(7, 0x48);
        return true;
    }
};
}

bool InstallWithManager(Machine& cpu, const Bytes& applet, const Emulator::Progress& progress) {
    return Manager(cpu).Install(applet, progress);
}
}
