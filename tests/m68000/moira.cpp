#include <cstdio>
#include "Moira.h"
#include "memory.h"

using namespace moira;

class Probe final : public Moira {
    u8 read8(u32 address) const override { return ReadByte(address); }
    u16 read16(u32 address) const override { return ReadWord(address); }
    u32 read32(u32 address) const override { return ReadLong(address); }
    void write8(u32, u8) const override {}
    void write16(u32, u16) const override {}
    void write32(u32, u32) const override {}

    void willExecute(M68kException, u16 vector) override {
        if(!firstVector) {
            firstVector = vector;
        }
    }
};

int main() {
    Probe cpu;
    cpu.setModel(CPUModel::M68000);
    for(opcode = 0; opcode < 65536; ++opcode) {
        cpu.reset();
        if(cpu.getPC() != Program || cpu.getIRD() != opcode) {
            return 1;
        }
        for(int index = 0; index < 8; ++index) {
            cpu.setD(index, 2);
            cpu.setA(index, Stack);
        }
        firstVector = 0;
        cpu.execute();
        std::printf("%04x %u step 0\n", opcode, firstVector);
    }
}
