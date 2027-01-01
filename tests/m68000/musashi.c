#include <stdio.h>
#include <stdlib.h>
#include "m68k.h"
#include "memory.h"

unsigned m68k_read_memory_8(unsigned address) { return ReadByte(address); }
unsigned m68k_read_memory_16(unsigned address) { return ReadWord(address); }
unsigned m68k_read_memory_32(unsigned address) { return ReadLong(address); }
void m68k_write_memory_8(unsigned address, unsigned value) {}
void m68k_write_memory_16(unsigned address, unsigned value) {}
void m68k_write_memory_32(unsigned address, unsigned value) {}

void AuditVector(unsigned vector) {
    if(!firstVector) {
        firstVector = vector;
    }
}

static unsigned steps;

static void CheckFetch(unsigned pc) {
    // Some handlers charge zero cycles on this CPU. End after this dispatch.
    m68k_end_timeslice();
    if(pc != Program || ++steps != 1) {
        abort();
    }
}

int main(void) {
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_set_instr_hook_callback(CheckFetch);
    for(opcode = 0; opcode < 65536; ++opcode) {
        m68k_pulse_reset();
        m68k_execute(1); // Consume reset cycles before the instruction budget.
        for(int index = 0; index < 8; ++index) {
            m68k_set_reg(M68K_REG_D0 + index, 2);
            m68k_set_reg(M68K_REG_A0 + index, Stack);
        }
        firstVector = 0;
        steps = 0;
        m68k_execute(1);
        if(steps != 1 || m68k_get_reg(NULL, M68K_REG_IR) != opcode) {
            return 1;
        }
        printf("%04x %u step 0\n", opcode, firstVector);
    }
}
