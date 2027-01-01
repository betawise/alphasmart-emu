#include <unicorn/unicorn.h>
#include <unicorn/m68k.h>

int main(int argc, char** argv) {
    // Control run for the pinned upstream enum/initialization table mismatch.
    int model = argc == 1 ? UC_CPU_M68K_M68000 : UC_CPU_M68K_M5206;
    uc_engine* cpu;
    unsigned status = 0x2700;
    if(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu) ||
       uc_ctl_set_cpu_model(cpu, model) ||
       uc_mem_map(cpu, 0x1000, 0x1000, UC_PROT_ALL) ||
       uc_reg_write(cpu, UC_M68K_REG_SR, &status)) {
        return 1;
    }
    // The instrumented translator exits before executing any guest code.
    uc_emu_start(cpu, 0x1000, 0x1100, 0, 1);
    return 1;
}
