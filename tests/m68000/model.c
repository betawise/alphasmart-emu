// Check model selection through the unmodified public library.
#include <stdio.h>
#include <stdlib.h>
#include <unicorn/unicorn.h>
#include <unicorn/m68k.h>

static unsigned vector;

static void RecordException(uc_engine* cpu, uint32_t number, void* data) {
    vector = number;
    uc_emu_stop(cpu);
}

static void Check(uc_err result) {
    if(result != UC_ERR_OK) {
        fprintf(stderr, "%s\n", uc_strerror(result));
        exit(1);
    }
}

static void Probe(int model, unsigned opcode) {
    uc_engine* cpu;
    uc_hook hook;
    unsigned status = 0x2700;
    unsigned stack = 0x1800;
    const unsigned char returnAddress[4] = {0, 0, 0x10, 2};
    unsigned char program[8] = {opcode >> 8, opcode & 255};
    Check(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu));
    Check(uc_ctl_set_cpu_model(cpu, model));
    Check(uc_mem_map(cpu, 0x1000, 0x1000, UC_PROT_ALL));
    Check(uc_mem_write(cpu, 0x1000, program, sizeof(program)));
    Check(uc_mem_write(cpu, stack, returnAddress, sizeof(returnAddress)));
    Check(uc_reg_write(cpu, UC_M68K_REG_SR, &status));
    Check(uc_reg_write(cpu, UC_M68K_REG_A7, &stack));
    Check(uc_hook_add(cpu, &hook, UC_HOOK_INTR, RecordException, NULL, 1, 0));
    vector = 0;
    Check(uc_emu_start(cpu, 0x1000, 0x1002, 0, 1));
    printf("model %d word %04x vector %u\n", model, opcode, vector);
    Check(uc_close(cpu));
}

int main(void) {
    for(int model = 0; model <= 1; ++model) {
        Probe(model, 0x4e71); // NOP
        Probe(model, 0x4afc); // ILLEGAL
        Probe(model, 0x4e74); // RTD
        Probe(model, 0x4808); // LINK.L
        Probe(model, 0x4e76); // TRAPV
        Probe(model, 0x4e77); // RTR
    }
}
