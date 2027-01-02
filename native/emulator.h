// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "media.h"
#include <functional>
#include <memory>
#include <span>

namespace standalone {
// Owner-thread API. Time is supplied by the host in 32768 Hz ticks.
// Frames contain one byte per pixel, 1 for ink, in physical scan order.
struct Board;
class Emulator {
    friend class UsbSocket;
    Board& Hardware();
    struct State;
    std::unique_ptr<State> state;
public:
    explicit Emulator(const Media& media, const Bytes& session = {});
    ~Emulator();
    void Run(unsigned ticks);
    void Key(unsigned usage, bool down);
    void ReleaseKeys();
    void Reset();
    using Progress = std::function<bool(size_t, size_t)>;
    void AddApplet(const Bytes& applet, const Progress& progress = {});
    Bytes Save() const;
    Bytes Frame() const;
    // Borrowed until reset, installation or destruction.
    std::span<const uint8_t> Ram() const;
    Model Device() const;
    unsigned Width() const;
    unsigned Height() const;
    uint64_t Ticks() const;
    void Disconnect();
    void AttachPrinter(bool attached);
    bool PrinterAttached() const;
    std::span<const uint8_t> PrinterOutput() const;
    // Returns bytes consumed, or zero until a whole packet is buffered.
    size_t Packet(std::span<const uint8_t> request, Bytes& response);
};
}
