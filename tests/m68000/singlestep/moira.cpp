#include <cstdio>
#include "Moira.h"
#include "bus.h"

using namespace moira;

class Probe final : public Moira {
    u8 read8(u32 address) const override { return ReadByte(address); }
    u16 read16(u32 address) const override { return ReadWord(address); }
    u32 read32(u32 address) const override { return ReadLong(address); }
    void write8(u32 address, u8 value) const override { WriteByte(address, value); }
    void write16(u32 address, u16 value) const override { WriteWord(address, value); }
    void write32(u32 address, u32 value) const override { WriteLong(address, value); }

    void willExecute(M68kException, u16 vector) override {
        if(!firstVector) {
            firstVector = vector;
        }
    }
};

static Probe cpu;

static void ExecuteCase() {
    cpu.reset();
    cpu.setSR(initial[Status]);
    for(int index = 0; index < 8; index++) {
        cpu.setD(index, initial[index]);
    }
    for(int index = 0; index < 7; index++) {
        cpu.setA(index, initial[index + 8]);
    }
    cpu.setUSP(initial[UserStack]);
    cpu.setISP(initial[SupervisorStack]);
    cpu.jump(initial[ProgramCounter]);
    firstVector = 0;
    cpu.execute();
    for(int index = 0; index < 8; index++) {
        actual[index] = cpu.getD(index);
    }
    for(int index = 0; index < 7; index++) {
        actual[index + 8] = cpu.getA(index);
    }
    actual[UserStack] = cpu.getUSP();
    actual[SupervisorStack] = cpu.getISP();
    actual[Status] = cpu.getSR();
    actual[ProgramCounter] = cpu.getPC();
}

int main() {
    cpu.setModel(CPUModel::M68000);
    RunCases(ExecuteCase);
}
