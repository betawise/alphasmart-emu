// SPDX-License-Identifier: GPL-3.0-or-later
#include "machine.h"
#include "m68k.h"
#include <cstdlib>
#include <new>

namespace {
// Musashi has process-global CPU state. The headless runner switches
// contexts on one thread, only between complete execution steps.
standalone::Machine* active = nullptr;

int Acknowledge(int level) {
    return active->board.vz.irq_vector(level);
}
}

extern "C" {
void dragonball_bus();
int dragonball_stopped();
int dragonball_halted();

unsigned m68k_read_memory_8(unsigned address) {
    // The bus can return the word containing an odd flash byte. Unlike
    // Moira, Musashi declares even this callback with an unsigned result.
    return uint8_t(active->Fetch<false>(address));
}

unsigned m68k_read_memory_16(unsigned address) {
    return active->Fetch<true>(address);
}

unsigned m68k_read_memory_32(unsigned address) {
    unsigned high = m68k_read_memory_16(address);
    return (high << 16) | m68k_read_memory_16(address + 2);
}

void m68k_write_memory_8(unsigned address, unsigned value) {
    active->Store<false>(address, value);
}

void m68k_write_memory_16(unsigned address, unsigned value) {
    active->Store<true>(address, value);
}

void m68k_write_memory_32(unsigned address, unsigned value) {
    m68k_write_memory_16(address, value >> 16);
    m68k_write_memory_16(address + 2, value);
}
}

namespace standalone {
Machine::Machine() : context(std::calloc(1, m68k_context_size())) {
    if(!context) throw std::bad_alloc();
}

Machine::~Machine() {
    if(active == this) active = nullptr;
    std::free(context);
}

void Machine::Activate() {
    if(active == this) return;
    if(active) m68k_get_context(active->context);
    active = this;
    m68k_set_context(context);
}

void Machine::Start() {
    Activate();
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    dragonball_bus();
    m68k_set_int_ack_callback(Acknowledge);
    m68k_pulse_reset();
}

bool Machine::isStopped() {
    Activate();
    return dragonball_stopped();
}

void Machine::Execute(int level) {
    Activate();
    m68k_set_irq(level);
    if(!level && dragonball_stopped()) {
        board.Advance(board.IdleCycles());
        return;
    }
    // A one-cycle budget executes one whole instruction. Interrupt entry
    // may also execute the first handler instruction in the same call.
    int cycles = m68k_execute(1);
    if(dragonball_halted()) throw std::runtime_error("Musashi halted");
    if(cycles <= 0) throw std::runtime_error("Musashi made no progress");
    board.Advance(cycles);
}
}
