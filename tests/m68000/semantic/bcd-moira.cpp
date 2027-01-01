// Run the same flat image as Linux-user QEMU, intercepting write and exit.
#include <cstdio>
#include <cstdlib>
#include "Moira.h"
#include "../singlestep/bus.h"

using namespace moira;

class DecimalProbe final : public Moira {
    u8 read8(u32 address) const override { return ReadByte(address); }
    u16 read16(u32 address) const override { return ReadWord(address); }
    u32 read32(u32 address) const override { return ReadLong(address); }
    void write8(u32 address, u8 value) const override { WriteByte(address, value); }
    void write16(u32 address, u16 value) const override { WriteWord(address, value); }
    void write32(u32 address, u32 value) const override { WriteLong(address, value); }

    void willExecute(M68kException, u16 vector) override {
        std::fprintf(stderr, "Unexpected vector %u at %08x\n", vector, getPC());
        std::abort();
    }
};

int main() {
    constexpr unsigned entry = 0x4000;
    constexpr unsigned stack = 0x80000;
    constexpr unsigned trap = 0x4e40;
    ram = static_cast<uint8_t*>(std::calloc(BusSize, 1));
    if(!ram || !std::fread(ram + entry, 1, stack - entry, stdin) ||
       !std::feof(stdin) || std::ferror(stdin)) {
        return 2;
    }

    WriteLong(0, stack);
    WriteLong(4, entry);
    DecimalProbe cpu;
    cpu.setModel(CPUModel::M68000);
    cpu.reset();
    cpu.setSR(0);
    cpu.setUSP(stack);
    for(;;) {
        if(cpu.getIRD() != trap) {
            cpu.execute();
            continue;
        }
        if(cpu.getD(0) == 1) {
            return cpu.getD(1) == 0 ? 0 : 1;
        }
        unsigned offset = cpu.getD(2);
        unsigned length = cpu.getD(3);
        if(cpu.getD(0) != 4 || cpu.getD(1) != 1 || offset >= BusSize ||
           length > BusSize - offset ||
           std::fwrite(ram + offset, 1, length, stdout) != length) {
            return 2;
        }
        cpu.setD(0, length);
        cpu.jump(cpu.getPC() + 2);
    }
}
