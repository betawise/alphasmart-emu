#include <unicorn/unicorn.h>
#include <unicorn/m68k.h>
#include "cases.h"

static uc_engine *cpu;
static uc_context *pristine;

static void Check(uc_err error) {
    if(error) {
        fprintf(stderr, "%s\n", uc_strerror(error));
        abort();
    }
}

static void ObserveWrite(uc_engine *engine, uc_mem_type type, uint64_t address,
                         int size, int64_t value, void *data) {
    SstTouchPage(address);
    SstTouchPage(address + size - 1);
}

static void ObserveVector(uc_engine *engine, uint32_t vector, void *data) {
    firstVector = vector;
    Check(uc_emu_stop(engine));
}

static void ExecuteCase(void) {
    uint32_t pc = initial[ProgramCounter];
    Check(uc_context_restore(cpu, pristine));
    Check(uc_ctl_remove_cache(cpu, pc, pc + 2));
    Check(uc_reg_write(cpu, UC_M68K_REG_SR, &initial[Status]));
    for(int index = 0; index < 8; index++) {
        Check(uc_reg_write(cpu, UC_M68K_REG_D0 + index, &initial[index]));
    }
    for(int index = 0; index < 7; index++) {
        Check(uc_reg_write(cpu, UC_M68K_REG_A0 + index, &initial[index + 8]));
    }
    Check(uc_reg_write(cpu, UC_M68K_REG_CR_USP, &initial[UserStack]));
    Check(uc_reg_write(cpu, UC_M68K_REG_CR_ISP, &initial[SupervisorStack]));
    int active = initial[Status] & 0x2000 ? SupervisorStack : UserStack;
    Check(uc_reg_write(cpu, UC_M68K_REG_A7, &initial[active]));
    Check(uc_emu_start(cpu, pc, UINT64_MAX, 0, 0));
    for(int index = 0; index < 8; index++) {
        Check(uc_reg_read(cpu, UC_M68K_REG_D0 + index, &actual[index]));
    }
    for(int index = 0; index < 7; index++) {
        Check(uc_reg_read(cpu, UC_M68K_REG_A0 + index, &actual[index + 8]));
    }
    Check(uc_reg_read(cpu, UC_M68K_REG_SR, &actual[Status]));
    Check(uc_reg_read(cpu, UC_M68K_REG_PC, &actual[ProgramCounter]));
    Check(uc_reg_read(cpu, UC_M68K_REG_CR_USP, &actual[UserStack]));
    Check(uc_reg_read(cpu, UC_M68K_REG_CR_ISP, &actual[SupervisorStack]));
    active = actual[Status] & 0x2000 ? SupervisorStack : UserStack;
    Check(uc_reg_read(cpu, UC_M68K_REG_A7, &actual[active]));
}

int main(int argc, char **argv) {
    uc_hook writes, exceptions;
    int model = argc == 1 ? UC_CPU_M68K_M68000 : UC_CPU_M68K_M5206;
    Check(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu));
    Check(uc_ctl_set_cpu_model(cpu, model));
    ram = calloc(BusSize, 1);
    for(unsigned bank = 0; bank < 256; bank++) {
        Check(uc_mem_map_ptr(cpu, (uint64_t)bank << 24, BusSize, UC_PROT_ALL, ram));
    }
    Check(uc_hook_add(cpu, &writes, UC_HOOK_MEM_WRITE, ObserveWrite, NULL, 1, 0));
    Check(uc_hook_add(cpu, &exceptions, UC_HOOK_INTR, ObserveVector, NULL, 1, 0));
    Check(uc_context_alloc(cpu, &pristine));
    Check(uc_context_save(cpu, pristine));
    RunCases(ExecuteCase);
    uc_context_free(pristine);
    Check(uc_close(cpu));
}
