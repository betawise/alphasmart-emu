// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <vector>

// The instruction fixtures use the standard 24-bit external bus.
// Preserve full address registers, wrapping only at the memory boundary.
using Byte = uint8_t;
using Word = uint16_t;
using Long = uint32_t;
constexpr Long Mask = 0xffffff;
inline std::vector<Byte> memory(Mask + 1);
#ifdef TRACK_WRITES
// Clear even unexpected writes between independent test cases.
inline std::vector<Long> dirty;
#endif
inline void WriteByte(Long address, Byte value) {
#ifdef TRACK_WRITES
    dirty.push_back(address & Mask);
#endif
    memory[address & Mask] = value;
}
inline Word ReadWord(Long address) {
    return (memory[address & Mask] << 8) | memory[(address + 1) & Mask];
}
inline void WriteWord(Long address, Word value) {
    WriteByte(address, value >> 8);
    WriteByte(address + 1, value);
}

// D0-D7, A0-A6, user and supervisor SP, SR and next prefetch address.
using Registers = std::array<Long, 19>;

#ifdef ALPHA_UNICORN
#include "flat-unicorn.h"
#elif defined(ALPHA_MUSASHI)
#include "m68k.h"
extern "C" {
unsigned m68k_read_memory_8(unsigned address) { return memory[address & Mask]; }
unsigned m68k_read_memory_16(unsigned address) { return ReadWord(address); }
unsigned m68k_read_memory_32(unsigned address) {
    return (Long(ReadWord(address)) << 16) | ReadWord(address + 2);
}
void m68k_write_memory_8(unsigned address, unsigned value) { WriteByte(address, value); }
void m68k_write_memory_16(unsigned address, unsigned value) { WriteWord(address, value); }
void m68k_write_memory_32(unsigned address, unsigned value) {
    WriteWord(address, value >> 16);
    WriteWord(address + 2, value);
}
}

struct Flat {
    Flat() {
        m68k_init();
        m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    }

    void Load(const Registers& state) {
        m68k_pulse_reset();
        m68k_execute(1); // Consume the reset latency before timing the instruction.
        for(int i = 0; i < 15; ++i) m68k_set_reg(m68k_register_t(M68K_REG_D0 + i), state[i]);
        m68k_set_reg(M68K_REG_SR, state[17]);
        m68k_set_reg(M68K_REG_USP, state[15]);
        m68k_set_reg(M68K_REG_ISP, state[16]);
        m68k_set_reg(M68K_REG_PC, state[18] - 4);
    }

    Registers Save() const {
        Registers state{};
        for(int i = 0; i < 15; ++i)
            state[i] = m68k_get_reg(nullptr, m68k_register_t(M68K_REG_D0 + i));
        state[15] = m68k_get_reg(nullptr, M68K_REG_USP);
        state[16] = m68k_get_reg(nullptr, M68K_REG_ISP);
        state[17] = m68k_get_reg(nullptr, M68K_REG_SR);
        state[18] = m68k_get_reg(nullptr, M68K_REG_PC) + 4;
        return state;
    }

    unsigned Step() { return m68k_execute(1); }
};
#else
#include "Moira.h"
struct Flat final : moira::Moira {
    Byte read8(Long address) const override { return memory[address & Mask]; }
    Word read16(Long address) const override { return ReadWord(address); }
    Long read32(Long address) const override {
        return (Long(ReadWord(address)) << 16) | ReadWord(address + 2);
    }
    void write8(Long address, Byte value) const override { WriteByte(address, value); }
    void write16(Long address, Word value) const override { WriteWord(address, value); }
    void write32(Long address, Long value) const override {
        WriteWord(address, value >> 16);
        WriteWord(address + 2, value);
    }

    void Load(const Registers& state) {
        clearState();
        for(int i = 0; i < 8; ++i) setD(i, state[i]);
        for(int i = 0; i < 7; ++i) setA(i, state[8 + i]);
        setSR(state[17]);
        setUSP(state[15]);
        setISP(state[16]);
        jump(state[18] - 4);
    }

    Registers Save() const {
        Registers state{};
        for(int i = 0; i < 8; ++i) state[i] = getD(i);
        for(int i = 0; i < 7; ++i) state[8 + i] = getA(i);
        state[15] = getUSP();
        state[16] = getISP();
        state[17] = getSR();
        state[18] = getPC() + 4;
        return state;
    }

    unsigned Step() {
        auto start = getClock();
        execute();
        return getClock() - start;
    }
};
#endif
