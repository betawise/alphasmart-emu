// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace standalone {
// Full-speed USB printer function shared by the two downstream controllers.
// The guest generates the printer-language stream; the emulator retains it
// as opaque bytes for the host to export.
class UsbPrinter {
    using Byte = uint8_t;
    using Word = uint16_t;
    using enum neo_usb::handshake;
    std::array<Byte,128> control{};
    unsigned size = 0, cursor = 0;
    Byte address = 0, nextAddress = 0, configuration = 0;
    Byte nextConfiguration = 0;
    bool reading = false, pending = false, rejected = false;
    bool dataToggle = true, bulkToggle = false;
    bool mounted = false;
    std::vector<Byte> output;

    void Setup(const Byte* request) {
        constexpr Byte device[] = {18,1,0x10,1,0,0,0,64,0xff,0xff,0x61,0x11,0,1,1,2,0,1};
        // Protocol 1 needs only the bulk OUT endpoint; status and the
        // IEEE 1284 ID are available on the control pipe.
        constexpr Byte config[] = {9,2,25,0,1,1,0,0x80,25,9,4,0,0,1,7,1,1,0,
                                   7,5,1,2,64,0,0};
        constexpr std::string_view id = "MFG:NEO-emu;MDL:Virtual USB Printer;CMD:PCL,POSTSCRIPT;CLS:PRINTER;";
        auto value = Word(request[2] | request[3]<<8);
        auto count = Word(request[6] | request[7]<<8);
        cursor = size = 0;
        reading = request[0] & 0x80;
        nextAddress = address;
        nextConfiguration = configuration;
        dataToggle = pending = true;
        rejected = false;
        auto reply = [&](std::span<const Byte> bytes) {
            size = std::min<unsigned>(count, bytes.size());
            std::copy_n(bytes.begin(), size, control.begin());
        };
        switch((request[0]<<8) | request[1]) {
        case 0x8006: {
            if(value == 0x100) reply(device);
            else if(value == 0x200) reply(config);
            else if(value == 0x300) {
                constexpr Byte languages[] = {4,3,9,4};
                reply(languages);
            } else if(value == 0x301 || value == 0x302) {
                std::string_view text = value == 0x301 ? "NEO virtual printer" : "Virtual USB Printer";
                control[0] = 2 + 2*text.size();
                control[1] = 3;
                for(size_t i = 0; i < text.size(); ++i) {
                    control[2+2*i] = text[i];
                    control[3+2*i] = 0;
                }
                size = std::min<unsigned>(count, control[0]);
            } else rejected = true;
            break;
        }
        case 0x0005: if(value <= 127) nextAddress = value; else rejected = true; break;
        case 0x0009: if(value <= 1) nextConfiguration = value; else rejected = true; break;
        case 0x8008: reply({&configuration,1}); break;
        case 0x8000: case 0x8100: case 0x8200: {
            constexpr Byte status[] = {0,0};
            reply(status);
            break;
        }
        case 0x0201: case 0x2102: bulkToggle = false; break;
        case 0xa100: case 0xa000:
            control[0] = 0;
            control[1] = id.size()+2;
            std::copy(id.begin(), id.end(), control.begin()+2);
            size = std::min<unsigned>(count, id.size()+2);
            break;
        case 0xa101: case 0xa001: {
            constexpr Byte ready[] = {0x18};
            reply(ready);
            break;
        }
        default: rejected = true;
        }
    }

public:
    enum class Pid { Setup, Out, In };
    bool Attached() const { return mounted; }
    void Attach(bool value) { mounted = value; ResetBus(); }
    void ResetBus() { address = configuration = 0; pending = bulkToggle = false; }
    std::span<const Byte> Output() const { return output; }

    neo_usb::reply Transfer(Pid pid, Byte addr, Byte endpoint, bool toggle,
                            Byte* bytes, Word count) {
        if(!mounted || addr != address) return {timeout};
        if(!endpoint) {
            if(pid == Pid::Setup) {
                if(count != 8) return {pid_error};
                Setup(bytes);
                return {ack,8};
            }
            if(rejected) return {stall};
            if(!pending) return {nak};
            if(pid == Pid::In) {
                if(toggle != dataToggle) return {toggle_mismatch};
                if(!reading) {
                    address = nextAddress;
                    if(configuration != nextConfiguration) bulkToggle = false;
                    configuration = nextConfiguration;
                    pending = false;
                    return {ack};
                }
                Word length = std::min<unsigned>(count,size-cursor);
                std::copy_n(control.begin()+cursor,length,bytes);
                cursor += length;
                dataToggle = !dataToggle;
                return {ack,length};
            }
            if(reading && !count && toggle) pending = false;
            return {ack,count};
        }
        if(!configuration) return {nak};
        if(pid != Pid::Out || endpoint != 1) return {stall};
        if(toggle == bulkToggle) {
            output.insert(output.end(), bytes, bytes+count);
            bulkToggle = !bulkToggle;
        }
        return {ack,count};
    }
};
}
