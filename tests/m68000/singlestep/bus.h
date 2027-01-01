#include "cases.h"

static unsigned ReadByte(unsigned address) {
    return ram[address % BusSize];
}

static unsigned ReadWord(unsigned address) {
    return (ReadByte(address) << 8) | ReadByte(address + 1);
}

static unsigned ReadLong(unsigned address) {
    return (ReadWord(address) << 16) | ReadWord(address + 2);
}

static void WriteByte(unsigned address, unsigned value) {
    SstTouchPage(address);
    ram[address % BusSize] = value;
}

static void WriteWord(unsigned address, unsigned value) {
    WriteByte(address, value >> 8);
    WriteByte(address + 1, value);
}

static void WriteLong(unsigned address, unsigned value) {
    WriteWord(address, value >> 16);
    WriteWord(address + 2, value);
}
