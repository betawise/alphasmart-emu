// Included from target/m68k/cpu.c in the disposable system emulator.
#include "accel/tcg/cpu-loop.h"
#include "exec/cputlb.h"
#include "exec/translation-block.h"
#include "hw/core/boards.h"
#include "system/memory.h"
#include "cases.h"

static CPUState *processor;
static CPUM68KState pristine;
static unsigned oddFetches;
static unsigned oddAddressErrors;

static void ExecuteCase(void) {
    CPUState *cpu = processor;
    CPUM68KState *env = cpu_env(cpu);
    *env = pristine;
    cpu->exception_index = -1;
    cpu->halted = 0;
    cpu->exit_request = 0;
    cpu->neg.icount_decr.u16.high = 0;
    cpu_m68k_set_sr(env, initial[Status]);
    memcpy(env->dregs, initial, 8 * sizeof(uint32_t));
    memcpy(env->aregs, initial + 8, 7 * sizeof(uint32_t));
    env->sp[M68K_USP] = initial[UserStack];
    env->sp[M68K_SSP] = initial[SupervisorStack];
    env->sp[M68K_ISP] = initial[SupervisorStack];
    env->aregs[7] = env->sp[env->current_sp];
    env->pc = initial[ProgramCounter];
    unsigned physical = env->pc % BusSize;
    tlb_flush(cpu);
    tb_invalidate_phys_range(cpu, physical, physical + 1);
    cpu_exec_step_atomic(cpu);
    if(cpu->exception_index == EXCP_RTE) {
        m68k_cpu_do_interrupt(cpu);
        cpu->exception_index = -1;
    }
    /* An odd destination may fault only when the next TB starts. The
       translator adapter stops before decoding another instruction. */
    if(cpu->exception_index == -1 && (env->pc & 1)) {
        oddFetches++;
        cpu_exec_step_atomic(cpu);
        if(cpu->exception_index == EXCP_ADDRESS) {
            oddAddressErrors++;
        }
    }
    if(cpu->exception_index >= 0 && cpu->exception_index < EXCP_RTE) {
        firstVector = cpu->exception_index;
        m68k_cpu_do_interrupt(cpu);
    }
    memcpy(actual, env->dregs, 8 * sizeof(uint32_t));
    memcpy(actual + 8, env->aregs, 7 * sizeof(uint32_t));
    env->sp[env->current_sp] = env->aregs[7];
    actual[UserStack] = env->sp[M68K_USP];
    actual[SupervisorStack] = env->sp[M68K_SSP];
    actual[Status] = env->sr | cpu_m68k_get_ccr(env);
    actual[ProgramCounter] = env->pc;
}

void SstRun(CPUState *cpu) {
    processor = cpu;
    pristine = *cpu_env(cpu);
    ram = memory_region_get_ram_ptr(current_machine->ram);
    RunCases(ExecuteCase);
    fprintf(stderr, "QEMU odd fetches: %u, vector 3: %u\n",
            oddFetches, oddAddressErrors);
    _Exit(0);
}
