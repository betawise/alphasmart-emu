// Run the assembled DebugTool function with a synthetic 68000 caller.
#include <cstdio>
#include <cstdlib>
#include "Moira.h"
#include "../singlestep/bus.h"

using namespace moira;

class FaultProbe final : public Moira {
public:
    unsigned faults = 0;

    u8 read8(u32 address) const override { return ReadByte(address); }
    u16 read16(u32 address) const override { return ReadWord(address); }
    u32 read32(u32 address) const override { return ReadLong(address); }
    void write8(u32 address, u8 value) const override { WriteByte(address, value); }
    void write16(u32 address, u16 value) const override { WriteWord(address, value); }
    void write32(u32 address, u32 value) const override { WriteLong(address, value); }

    void willExecute(M68kException, u16 vector) override {
        if(vector != 3 || ++faults > 14) {
            std::abort();
        }
    }
};

int main(int argc, char** argv) {
    if(argc != 2 && argc != 3 && argc != 10 && argc != 12 && argc != 16) {
        return 2;
    }
    const bool batch = argc == 16;
    const bool checksum = argc == 3 && !strcmp(argv[2], "sum");
    const bool calls = argc == 3 && !strcmp(argv[2], "calls");
    const bool dispatch = argc == 10 || argc == 12;
    const bool wrapper = batch || checksum;
    const unsigned length = calls ? 114 : (wrapper ? 222 : (dispatch ? 128 : 84));
    const unsigned expectedFaults = calls ? 2 : (wrapper ? 14 : (dispatch ? 0 : 1));
    const unsigned limit = dispatch ? 16000000 : 700;
    constexpr unsigned entry = 0x1286;
    constexpr unsigned stack = 0x8000;
    constexpr unsigned caller = 0x2000;
    constexpr unsigned previous = 0x3000;
    constexpr unsigned status = 0x2315;
    ram = static_cast<uint8_t*>(calloc(BusSize, 1));
    memset(ram + entry, 0xa5, 256);
    if(fread(ram + entry, 1, length, stdin) != length || fgetc(stdin) != EOF) {
        return 2;
    }
    WriteLong(0, stack);
    WriteLong(4, entry + (wrapper ? 0x54 : 0));
    WriteLong(12, previous);
    WriteLong(stack, caller);
    FaultProbe cpu;
    cpu.setModel(CPUModel::M68000);
    cpu.reset();
    cpu.setSR(status);
    cpu.setD(2, 0x12345678);
    cpu.setA(2, 0x89abcdef);
    cpu.setA(3, 0x76543210);
    for(unsigned steps = 0; steps < limit && cpu.getPC() != caller; steps++) {
        cpu.execute();
    }
    printf("Moira %08X\n", cpu.getD(0));
    // The single and call probes promise to restore the caller's CCR.
    const unsigned statusMask = wrapper || dispatch ? 0xffe0 : 0xffff;
    if(cpu.getPC() != caller || cpu.faults != expectedFaults || cpu.getISP() != stack + 4 ||
       cpu.getD(2) != 0x12345678 || cpu.getA(2) != 0x89abcdef ||
       cpu.getA(3) != 0x76543210 || ((cpu.getSR() ^ status) & statusMask) || ReadLong(12) != previous ||
       cpu.getD(0) != std::strtoul(argv[1], nullptr, 16)) {
        return 1;
    }
    if(dispatch) {
        for(unsigned index = 0; index < unsigned(argc - 2); ++index) {
            unsigned signature = ReadLong(entry + 128 + index * 4);
            printf(" %08X", signature);
            if(signature != std::strtoul(argv[index + 2], nullptr, 16)) {
                return 1;
            }
        }
        puts("");
    }
    if(batch) {
        if(ReadWord(entry + 0xde) != 0xa5a5 || ReadLong(entry + 0xfc) != 0xa5a5a5a5) {
            return 1;
        }
        for(unsigned index = 0; index < 14; ++index) {
            unsigned value = ReadWord(entry + 0xe0 + 2 * index);
            printf(" %04X", value);
            if(value != std::strtoul(argv[index + 2], nullptr, 16)) {
                return 1;
            }
        }
        puts("");
    }
    return 0;
}
