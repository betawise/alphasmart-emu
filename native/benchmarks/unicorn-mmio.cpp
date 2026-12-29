// SPDX-License-Identifier: GPL-3.0-or-later
// Measure native Unicorn callback overhead without Python or device logic.
#include <unicorn/unicorn.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
constexpr uint32_t Code = 0x1000;
constexpr uint32_t Ram = 0x40000;
constexpr uint32_t Device = 0x02000000;
constexpr uint32_t Iterations = 500000;

struct Port {
    uint8_t value = 7;
    uint32_t reads = 0;
    uint32_t writes = 0;
};

uint64_t Read(uc_engine*, uint64_t, unsigned, void* data) {
    auto& port = *static_cast<Port*>(data);
    ++port.reads;
    return port.value;
}

void Write(uc_engine*, uint64_t, unsigned, uint64_t value, void* data) {
    auto& port = *static_cast<Port*>(data);
    ++port.writes;
    port.value = value;
}

void Check(uc_err result) {
    if(result != UC_ERR_OK) throw std::runtime_error(uc_strerror(result));
}

bool Fill(uc_engine*, uint64_t page, uc_mem_type, uc_tlb_entry* entry, void*) {
    entry->paddr = page;
    entry->perms = page == Code ? UC_PROT_ALL : uc_prot(UC_PROT_READ | UC_PROT_WRITE);
    return true;
}

double Run(unsigned mode, bool device) {
    // MOVE.B (A0),D2 / ADDQ.B #1,D2 / MOVE.B D2,(A0) / SUBQ.L #1,D1 / BNE.S
    constexpr uint8_t code[] = {0x14,0x10, 0x52,0x02, 0x10,0x82, 0x53,0x81, 0x66,0xf6};
    Port port;
    uc_engine* cpu;
    Check(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu));
    std::unique_ptr<uc_engine, decltype(&uc_close)> owner(cpu, uc_close);
    Check(uc_ctl_set_cpu_model(cpu, UC_CPU_M68K_M68000));
    if(mode) Check(uc_ctl_tlb_mode(cpu, UC_TLB_VIRTUAL));
    if(mode == 2) {
        uc_hook hook;
        Check(uc_hook_add(cpu, &hook, UC_HOOK_TLB_FILL, reinterpret_cast<void*>(Fill),
                          nullptr, 1, 0));
    }
    Check(uc_mem_map(cpu, 0, 0x80000, UC_PROT_ALL));
    Check(uc_mmio_map(cpu, Device, 4096, Read, &port, Write, &port));
    Check(uc_mem_write(cpu, Code, code, sizeof(code)));
    Check(uc_mem_write(cpu, Ram, &port.value, 1));
    uint32_t address = device ? Device : Ram;
    Check(uc_reg_write(cpu, UC_M68K_REG_A0, &address));
    Check(uc_reg_write(cpu, UC_M68K_REG_D1, &Iterations));
    auto start = std::chrono::steady_clock::now();
    Check(uc_emu_start(cpu, Code, Code + sizeof(code), 5000000, 0));
    auto elapsed = std::chrono::steady_clock::now() - start;
    uint32_t pc, count;
    Check(uc_reg_read(cpu, UC_M68K_REG_PC, &pc));
    Check(uc_reg_read(cpu, UC_M68K_REG_D1, &count));
    uint8_t value = port.value;
    if(!device) Check(uc_mem_read(cpu, Ram, &value, 1));
    if(pc != Code + sizeof(code) || count || value != uint8_t(7 + Iterations) ||
       port.reads != (device ? Iterations : 0) || port.writes != port.reads)
        throw std::runtime_error("unexpected execution result or callback count");
    return std::chrono::duration<double, std::milli>(elapsed).count();
}
}

int main() try {
    constexpr const char* names[] = {"cpu", "virtual", "split"};
    std::array<std::array<double, 9>, 6> times;
    for(unsigned trial = 0; trial < times[0].size(); ++trial) {
        for(unsigned i = 0; i < times.size(); ++i) {
            unsigned mode = (trial + i) % times.size();
            times[mode][trial] = Run(mode / 2, mode & 1);
        }
    }
    for(unsigned mode = 0; mode < times.size(); ++mode) {
        auto& samples = times[mode];
        std::sort(samples.begin(), samples.end());
        std::cout << names[mode / 2] << (mode & 1 ? " device " : " RAM ")
                  << samples[samples.size() / 2] << " ms\n";
    }
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
