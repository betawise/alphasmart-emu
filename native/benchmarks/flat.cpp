// SPDX-License-Identifier: GPL-3.0-or-later
// Execute a bounded, flat-memory benchmark supplied by unicorn-bench.py.
#include "flat.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    if(argc != 4) throw std::runtime_error("expected IMAGE END ITERATIONS");
    constexpr unsigned code = 0x1000;
    auto end = std::stoul(argv[2]);
    auto count = std::stoul(argv[3]);
    if(count > memory.size() - 0x800000 || end > Mask)
        throw std::runtime_error("benchmark outside memory");
    std::ifstream file(argv[1], std::ios::binary);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.read(reinterpret_cast<char*>(memory.data()), memory.size());
    Flat cpu;
    Registers state{};
    state[0] = 0x35;
    state[1] = count;
    state[8] = 0x100000;
    state[9] = 0x800000;
    state[16] = 0xff0000;
    state[17] = 0x2700;
    state[18] = code + 4;
    cpu.Load(state);
    auto start = std::chrono::steady_clock::now();
    for(unsigned i = 0; cpu.getPC() != end; ++i) {
        if(i >= 100000000) throw std::runtime_error("instruction limit");
        cpu.execute();
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    std::cout << std::chrono::duration<double>(elapsed).count() << ' '
              << cpu.getD(0) << ' ' << cpu.getD(1) << '\n';
    std::cout.write(reinterpret_cast<const char*>(memory.data() + 0x800000), count);
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
