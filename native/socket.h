// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "emulator.h"

namespace standalone {
// One explicit loopback peer. Poll on the emulation thread, even while the
// guest is asleep. The transport never owns the machine or its session.
class UsbSocket {
    struct Link;
    std::unique_ptr<Link> link;
public:
    UsbSocket();
    ~UsbSocket();
    void Open(Emulator& machine, unsigned port);
    void Close(Emulator& machine);
    void Poll(Emulator& machine);
    void Open(Board& machine, unsigned port);
    void Close(Board& machine);
    void Poll(Board& machine);
    bool Connected() const;
    std::string Status() const;
};
}
