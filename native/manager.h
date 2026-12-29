// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "emulator.h"

namespace standalone {
struct Machine;
bool InstallWithManager(Machine& cpu, const Bytes& applet, const Emulator::Progress& progress);
}
