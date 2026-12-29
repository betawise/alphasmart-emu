// SPDX-License-Identifier: MIT
#pragma once
#include "emulator.h"

namespace standalone {
struct Machine;
bool InstallWithManager(Machine& cpu, const Bytes& applet, const Emulator::Progress& progress);
}
