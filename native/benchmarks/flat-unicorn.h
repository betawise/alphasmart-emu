// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdexcept>
#include <unicorn/unicorn.h>

struct Flat {
    uc_engine* cpu = nullptr;
    Long pc = 0;
    bool event = false;

    static void Check(uc_err status) {
        if(status != UC_ERR_OK) throw std::runtime_error(uc_strerror(status));
    }

    static bool Fill(uc_engine*, uint64_t page, uc_mem_type, uc_tlb_entry* entry, void*) {
        entry->paddr = page & Mask;
        entry->perms = UC_PROT_ALL;
        return true;
    }

    static void Write(uc_engine*, uc_mem_type, uint64_t address, int size, int64_t, void*) {
        for(int i = 0; i < size; ++i) dirty.push_back((address + i) & Mask);
    }

    static void Exception(uc_engine* cpu, unsigned, void* opaque) {
        static_cast<Flat*>(opaque)->event = true;
        uc_emu_stop(cpu);
    }

    // Stop on entry to a branch destination. Sequential execution is
    // bounded separately so the translator never needs a second opcode.
    bool running = false;
    static void Block(uc_engine* cpu, uint64_t, unsigned, void* opaque) {
        auto& self = *static_cast<Flat*>(opaque);
        if(self.running) uc_emu_stop(cpu);
        self.running = true;
    }

    Flat() {
        Check(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu));
        Check(uc_ctl_set_cpu_model(cpu, UC_CPU_M68K_M68000));
        Check(uc_ctl_tlb_mode(cpu, UC_TLB_VIRTUAL));
        Check(uc_mem_map_ptr(cpu, 0, memory.size(), UC_PROT_ALL, memory.data()));
        Check(uc_ctl_exits_enable(cpu));
        uc_hook hook;
        Check(uc_hook_add(cpu, &hook, UC_HOOK_BLOCK, reinterpret_cast<void*>(Block), this, 1, 0));
        Check(uc_hook_add(cpu, &hook, UC_HOOK_TLB_FILL, reinterpret_cast<void*>(Fill), this, 1, 0));
        Check(uc_hook_add(cpu, &hook, UC_HOOK_MEM_WRITE, reinterpret_cast<void*>(Write), this, 1, 0));
        Check(uc_hook_add(cpu, &hook, UC_HOOK_INTR, reinterpret_cast<void*>(Exception), this, 1, 0));
    }

    ~Flat() { uc_close(cpu); }

    Long Get(int reg) {
        Long value = 0;
        Check(uc_reg_read(cpu, reg, &value));
        return value;
    }

    void Set(int reg, Long value) { Check(uc_reg_write(cpu, reg, &value)); }

    static int Register(int i) {
        return i < 8 ? UC_M68K_REG_D0 + i : UC_M68K_REG_A0 + i - 8;
    }

    void Load(const Registers& state) {
        event = false;
        pc = state[18] - 4;
        Check(uc_ctl_remove_cache(cpu, pc & Mask, (pc & Mask) + 12));
        for(int i = 0; i < 15; ++i) Set(Register(i), state[i]);
        Set(UC_M68K_REG_SR, state[17] ^ 0x2000);
        Set(UC_M68K_REG_A7, state[state[17] & 0x2000 ? 15 : 16]);
        Set(UC_M68K_REG_SR, state[17]);
        Set(UC_M68K_REG_A7, state[state[17] & 0x2000 ? 16 : 15]);
    }

    unsigned Step() {
        // Unicorn 2.1.4 can crash translating the arbitrary trailing bytes
        // of a sparse fixture with count=1. Supply every legal sequential
        // boundary (1..5 words). Also end translation at DBcc and RTS
        // destinations, derived exclusively from the initial state.
        uint64_t exits[6];
        for(unsigned i = 0; i < 5; ++i) exits[i] = Long(pc + (i + 1) * 2);
        unsigned count = 5;
        if((ReadWord(pc) & 0xf0f8) == 0x50c8) {
            Long target = pc + 2 + int16_t(ReadWord(pc + 2));
            if(target != pc) exits[count++] = target;
        } else if(ReadWord(pc) == 0x4e75) {
            Long sp = Get(UC_M68K_REG_A7);
            Long target = (Long(ReadWord(sp)) << 16) | ReadWord(sp + 2);
            if(target != pc) exits[count++] = target;
        }
        Check(uc_ctl_set_exits(cpu, exits, count));
        running = false;
        Check(uc_emu_start(cpu, pc, 0, 0, 0));
        return 0;
    }

    Registers Save() {
        Registers state{};
        if(event) return state;
        for(int i = 0; i < 15; ++i) state[i] = Get(Register(i));
        state[18] = Get(UC_M68K_REG_PC) + 4;
        // Materialize lazy flags through MOVE.W SR,D0, as in the board adapter.
        constexpr Long helper = 0xffff00;
        Word saved = ReadWord(helper);
        WriteWord(helper, 0x40c0);
        uint64_t end = helper + 2;
        Check(uc_ctl_set_exits(cpu, &end, 1));
        running = false;
        Check(uc_emu_start(cpu, helper, 0, 0, 0));
        WriteWord(helper, saved);
        if(event || Get(UC_M68K_REG_PC) != end)
            throw std::runtime_error("Unicorn SR sampling failed");
        state[17] = Get(UC_M68K_REG_D0) & 0xffff;
        bool supervisor = state[17] & 0x2000;
        state[supervisor ? 16 : 15] = Get(UC_M68K_REG_A7);
        Set(UC_M68K_REG_SR, state[17] ^ 0x2000);
        state[supervisor ? 15 : 16] = Get(UC_M68K_REG_A7);
        return state;
    }
};
