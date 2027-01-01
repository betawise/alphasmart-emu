// Synthetic reset vectors and one instruction followed by zero extensions.
// Writes are discarded. Only the first exception during one step matters.
#pragma once

enum { Program = 0x1000, Stack = 0x8000 };

static unsigned opcode;
static unsigned firstVector;

static unsigned ReadWord(unsigned address) {
    switch(address) {
        case 2: return Stack;
        case 6: return Program;
        case Program: return opcode;
        default: return 0;
    }
}

static unsigned ReadByte(unsigned address) {
    unsigned word = ReadWord(address & ~1u);
    return address & 1 ? word & 255 : word >> 8;
}

static unsigned ReadLong(unsigned address) {
    return (ReadWord(address) << 16) | ReadWord(address + 2);
}
