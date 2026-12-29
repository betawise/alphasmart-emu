// SPDX-License-Identifier: GPL-3.0-or-later
// The public CPU type selector couples the 68000 ISA to a 24-bit bus.
// DragonBall needs all address bits, including for instruction prefetch.
#include "m68kcpu.h"

void dragonball_bus(void) {
    CPU_ADDRESS_MASK = 0xffffffffu;
}

int dragonball_stopped(void) {
    return CPU_STOPPED & STOP_LEVEL_STOP;
}

int dragonball_halted(void) {
    return CPU_STOPPED & STOP_LEVEL_HALT;
}
