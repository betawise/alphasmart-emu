"""Add single-instruction boundaries and bus observation to private builds."""

from pathlib import Path

from instrument import instrument_musashi, replace_once


def edit(filename, anchor, replacement):
    path = Path(filename)
    path.write_text(replace_once(path.read_text(), anchor, replacement))


def instrument_qemu():
    edit(
        "qemu/accel/tcg/tcg-accel-ops.c",
        "    cpu_exec_start(cpu);",
        "    extern void SstRun(CPUState *);\n    SstRun(cpu);\n    cpu_exec_start(cpu);",
    )
    edit(
        "qemu/target/m68k/helper.c",
        "        tlb_set_page(cs, address & TARGET_PAGE_MASK,\n"
        "                     address & TARGET_PAGE_MASK,",
        "        extern void SstTouchPage(unsigned);\n"
        "        SstTouchPage(address);\n"
        "        tlb_set_page(cs, address & TARGET_PAGE_MASK,\n"
        "                     address & TARGET_PAGE_MASK & 0xffffff,",
    )
    edit(
        "qemu/target/m68k/translate.c",
        "dc->ss_active = (M68K_SR_TRACE(env->sr) == M68K_SR_TRACE_ANY_INS);",
        "dc->ss_active = false; /* Stop before the next trace exception, keeping the input SR. */",
    )
    # Probe a pending odd fetch even on older checkouts. If the CPU accepts
    # the fetch, stop before dispatching a second guest instruction.
    dispatch = "    opcode_table[insn](env, dc, insn);"
    edit(
        "qemu/target/m68k/translate.c",
        dispatch,
        """    if (dc->base.pc_next & 1) {
        tcg_gen_exit_tb(NULL, 0);
        dc->base.is_jmp = DISAS_NORETURN;
        dc->base.pc_next = dc->pc;
        return;
    }
""" + dispatch,
    )
    header = Path(__file__).with_name("qemu-run.h").resolve()
    with open("qemu/target/m68k/cpu.c", "a") as source:
        source.write(f'\n#include "{header}"\n')


def instrument_unicorn():
    # An indirect JMP may otherwise run a cached target in the same C call,
    # before the outer dispatch loop gets a chance to stop the probe.
    edit(
        "uc/qemu/target/m68k/translate.c",
        "tcg_gen_lookup_and_goto_ptr(tcg_ctx);",
        "tcg_gen_exit_tb(tcg_ctx, NULL, 0);",
    )
    edit(
        "uc/qemu/accel/tcg/translate-all.c",
        "gen_intermediate_code(cpu, tb, max_insns);",
        "gen_intermediate_code(cpu, tb, 1);",
    )
    dispatch = "cpu_loop_exec_tb(cpu, tb, &last_tb, &tb_exit);"
    edit(
        "uc/qemu/accel/tcg/cpu-exec.c",
        dispatch,
        dispatch + "\n            uc_emu_stop(uc);",
    )


if __name__ == "__main__":
    instrument_musashi(Path("mus"))
    instrument_qemu()
    instrument_unicorn()
