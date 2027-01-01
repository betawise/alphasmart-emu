"""Add observers to disposable Musashi, QEMU and Unicorn sources."""

import argparse
from pathlib import Path


def replace_once(source, anchor, replacement):
    if source.count(anchor) != 1:
        raise ValueError(f"Expected one source anchor: {anchor!r}")
    return source.replace(anchor, replacement)


def observe_reserved_size(source):
    # Record entry into QEMU's unreachable size case without substituting a
    # valid width. This path never returns a translated instruction.
    anchor = "static inline int insn_opsize(int insn)"
    source = replace_once(source, anchor, "static jmp_buf reserved_size;\n" + anchor)
    start = source.index(anchor)
    end = source.index("static inline int ext_opsize", start)
    checked = replace_once(
        source[start:end], "g_assert_not_reached();", "longjmp(reserved_size, 1);"
    )
    source = source[:start] + checked + source[end:]
    dispatch = "    opcode_table[insn](env, dc, insn);"
    return replace_once(
        source,
        dispatch,
        r"""    if (setjmp(reserved_size)) {
        printf("%04x -1 %s 0\n", audit_opcode, audit_handler);
        dc->base.is_jmp = DISAS_NORETURN;
        dc->base.pc_next = dc->pc;
        return;
    }
"""
        + dispatch,
    )


def instrument_decoder(source, unicorn):
    # Reuse the existing debug dispatch wrapper to identify the selected handler.
    source = replace_once(
        source,
        "#ifdef DEBUG_DISPATCH",
        """extern unsigned audit_opcode;
static int audit_exception;
static const char *audit_handler;
#if 1""",
    )
    source = replace_once(source, r'qemu_log("Dispatch " #name "\n");', "audit_handler = #name;")
    exception = "static void gen_exception(DisasContext *s, uint32_t dest, int nr)\n{"
    source = replace_once(source, exception, exception + "\n    audit_exception = nr;")
    dispatch = "    opcode_table[insn](env, dc, insn);"
    if unicorn:
        dispatch = "    ((disas_proc)env->opcode_table[insn])(env, dc, insn);"
    return replace_once(
        source,
        dispatch,
        """    if (IS_USER(dc) || insn != 0) {
        abort();
    }
    insn = audit_opcode;
    audit_exception = 0;
    audit_handler = NULL;
"""
        + dispatch
        + r"""
    if (!audit_handler) {
        abort();
    }
    printf("%04x %d %s %u\n", insn, audit_exception, audit_handler,
           (unsigned)(dc->pc - dc->base.pc_next));""",
    )


def instrument_translation_loop(source, unicorn):
    # One fresh TCG context per first word. Keep the real PC, zero-filled
    # extension stream and target flags. Never generate or run host code.
    start = "    tcg_func_start(tcg_ctx);"
    if unicorn:
        call = "    gen_intermediate_code(cpu, tb, max_insns);"
        translate = "        gen_intermediate_code(cpu, tb, 1);"
    else:
        call = "    cs->cc->tcg_ops->translate_code(cs, tb, max_insns, pc, host_pc);"
        source = replace_once(
            source,
            "    CPUState *cs = env_cpu(env);\n    tcg_ctx->cpu = cs;",
            "        tcg_ctx->cpu = env_cpu(env);",
        )
        translate = """        *max_insns = 1;
        tcg_ctx->cpu->cc->tcg_ops->translate_code(tcg_ctx->cpu, tb, max_insns, pc, host_pc);"""
    source = replace_once(
        source,
        start,
        """    extern unsigned audit_opcode;
    for (audit_opcode = 0; audit_opcode < 65536; audit_opcode++) {
        tcg_func_start(tcg_ctx);""",
    )
    return (
        replace_once(
            source,
            call,
            translate
            + """
    }
    fflush(stdout);
    _Exit(0);""",
        )
        + "\nunsigned audit_opcode;\n"
    )


def instrument(directory, unicorn):
    decoder = directory / "target/m68k/translate.c"
    translator = directory / "accel/tcg/translate-all.c"
    decoder_text = instrument_decoder(decoder.read_text(), unicorn)
    translator_text = instrument_translation_loop(translator.read_text(), unicorn)
    if not unicorn:
        decoder_text = observe_reserved_size(decoder_text)
    decoder.write_text(decoder_text)
    translator.write_text(translator_text)


def instrument_musashi(directory):
    header = directory / "m68kcpu.h"
    anchor = "static inline void m68ki_jump_vector(uint vector)\n{"
    observer = anchor + "\n    extern void AuditVector(unsigned);\n    AuditVector(vector);"
    header.write_text(replace_once(header.read_text(), anchor, observer))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scratch", type=Path, help="Disposable extracted sources only")
    root = parser.parse_args().scratch
    instrument(root / "qemu", False)
    instrument(root / "uc/qemu", True)
    instrument_musashi(root / "mus")
