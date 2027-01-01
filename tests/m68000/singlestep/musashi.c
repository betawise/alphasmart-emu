#include <stdio.h>
#include <stdlib.h>
#include "m68k.h"
#include "bus.h"

unsigned m68k_read_memory_8(unsigned address) { return ReadByte(address); }
unsigned m68k_read_memory_16(unsigned address) { return ReadWord(address); }
unsigned m68k_read_memory_32(unsigned address) { return ReadLong(address); }
void m68k_write_memory_8(unsigned address, unsigned value) { WriteByte(address, value); }
void m68k_write_memory_16(unsigned address, unsigned value) { WriteWord(address, value); }
void m68k_write_memory_32(unsigned address, unsigned value) { WriteLong(address, value); }

void AuditVector(unsigned vector) {
    if(!firstVector) {
        firstVector = vector;
    }
}

static unsigned steps;

static void CheckFetch(unsigned pc) {
    // Some handlers charge zero cycles on this CPU. End after this dispatch.
    m68k_end_timeslice();
    if(pc != initial[ProgramCounter] || ++steps != 1) {
        abort();
    }
}

static void ExecuteCase(void) {
    m68k_pulse_reset();
    m68k_execute(1);
    m68k_set_reg(M68K_REG_SR, initial[Status]);
    for(int index = 0; index < 15; index++) {
        m68k_set_reg(M68K_REG_D0 + index, initial[index]);
    }
    m68k_set_reg(M68K_REG_USP, initial[UserStack]);
    m68k_set_reg(M68K_REG_ISP, initial[SupervisorStack]);
    m68k_set_reg(M68K_REG_PC, initial[ProgramCounter]);
    firstVector = 0;
    steps = 0;
    m68k_execute(1);
    if(steps != 1) {
        abort();
    }
    for(int index = 0; index < 15; index++) {
        actual[index] = m68k_get_reg(NULL, M68K_REG_D0 + index);
    }
    actual[UserStack] = m68k_get_reg(NULL, M68K_REG_USP);
    actual[SupervisorStack] = m68k_get_reg(NULL, M68K_REG_ISP);
    actual[Status] = m68k_get_reg(NULL, M68K_REG_SR);
    actual[ProgramCounter] = m68k_get_reg(NULL, M68K_REG_PC);
}

int main(void) {
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_set_instr_hook_callback(CheckFetch);
    RunCases(ExecuteCase);
}
