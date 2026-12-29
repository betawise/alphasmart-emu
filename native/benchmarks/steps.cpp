// SPDX-License-Identifier: GPL-3.0-or-later
// Read the little-endian SingleStepTests/m68000 v1 binary format directly.
#define TRACK_WRITES
#include "flat.h"
#include "index.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
struct Input {
    std::ifstream file;

    explicit Input(const std::filesystem::path& path) : file(path, std::ios::binary) {
        file.exceptions(std::ios::badbit | std::ios::failbit);
    }

    Long Number(unsigned bytes = 4) {
        Long result = 0;
        for(unsigned i = 0; i < bytes; ++i) result |= Long(file.get()) << (8 * i);
        return result;
    }

    void Expect(Long value) {
        if(Number() != value) throw std::runtime_error("invalid vector record");
    }

    void Record(Long kind) {
        Number(); // record length
        Expect(kind);
    }
};

struct State {
    Registers regs;
    std::array<Long, 2> prefetch;
    std::vector<std::pair<Long, Word>> words;

    void Read(Input& input) {
        input.Record(0x01234567);
        for(auto& reg : regs) reg = input.Number();
        for(auto& word : prefetch) word = input.Number();
        auto count = input.Number();
        if(count > 65536) throw std::runtime_error("unexpected RAM size");
        words.resize(count);
        for(auto& [address, value] : words) {
            address = input.Number();
            value = input.Number(2);
        }
    }
};

// Secondary experiment on v1 only. Keep the raw corpus as the baseline.
// Force the brief, unscaled index form emitted by a 68000 assembler.
void BriefIndex(Long pc, State& after) {
    VisitIndexes(ReadWord(pc), [&](unsigned offset) {
        Long address = pc + 2 * offset;
        Word old = ReadWord(address);
        Word value = old & ~0x0700;
        if(old == value) return;
        WriteWord(address, value);
        // Preserve the expected code image unless the instruction wrote it.
        for(auto& [location, word] : after.words) {
            if(location == (address & Mask) && word == old) word = value;
        }
    });
}

void Compare(Flat& cpu, const std::filesystem::path& path, bool brief) {
    Input input(path);
    input.Expect(0x1a3f5d71);
    unsigned total = input.Number();
    // Musashi may deliver a trace exception before returning from execute.
    // Keep those vectors and address errors separate from ordinary steps.
    struct Counts {
        unsigned total = 0, state = 0;
#ifdef ALPHA_UNICORN
        unsigned events = 0, statusOnly = 0;
#else
        unsigned timing = 0, either = 0;
#endif
    } groups[2][2];
    State before, after;
    for(unsigned i = 0; i < total; ++i) {
        input.Record(0xabc12367);
        input.Record(0x89abcdef);
        input.file.ignore(input.Number());
        before.Read(input);
        after.Read(input);
        input.Record(0x456789ab);
        [[maybe_unused]] auto cycles = input.Number();
        bool fault = false;
        for(auto count = input.Number(); count; --count) {
            auto kind = input.Number(1);
            fault |= kind == 4 || kind == 5;
            input.file.ignore(kind ? 24 : 4);
        }

        for(auto [address, value] : before.words) WriteWord(address, value);
        auto pc = before.regs[18] - 4;
        if(ReadWord(pc) != before.prefetch[0] || ReadWord(pc + 2) != before.prefetch[1])
            throw std::runtime_error("initial prefetch differs from memory");
        if(brief) BriefIndex(pc, after);
        cpu.Load(before.regs);
        [[maybe_unused]] auto actual = cpu.Step();
        auto regs = cpu.Save();
        // The corpus records the next prefetch address. A privileged
        // STOP consumes its immediate without refilling either word.
        // The cores expose the resume PC, already at that address.
        if(before.prefetch[0] == 0x4e72 && (before.regs[17] & 0x2000))
            regs[18] -= 4;
        bool ramDiff = false;
        for(auto [address, value] : after.words) {
            ramDiff |= ReadWord(address) != value;
        }
        bool mismatch = ramDiff || regs != after.regs;
        for(auto address : dirty) memory[address] = 0;
        dirty.clear();
        bool trace = before.regs[17] & 0x8000;
        auto& counts = groups[trace][fault];
        ++counts.total;
#ifdef ALPHA_UNICORN
        if(cpu.event) {
            ++counts.events;
        } else if(mismatch) {
            ++counts.state;
            regs[17] = after.regs[17];
            if(!ramDiff && regs == after.regs) ++counts.statusOnly;
        }
#else
        counts.state += mismatch;
        counts.timing += actual != cycles;
        counts.either += mismatch || actual != cycles;
#endif
    }
    if(input.file.peek() != EOF) throw std::runtime_error("trailing input");
    for(unsigned trace : {0, 1}) {
        for(unsigned fault : {0, 1}) {
            auto& counts = groups[trace][fault];
            std::cout << path.filename().string() << ',' << trace << ',' << fault << ','
                      << counts.total << ',' << counts.state << ','
#ifdef ALPHA_UNICORN
                      << counts.events << ',' << counts.statusOnly << '\n';
#else
                      << counts.timing << ',' << counts.either << '\n';
#endif
        }
    }
}
}

int main(int argc, char** argv) try {
    bool brief = argc > 1 && std::string_view(argv[1]) == "--brief-index";
    int first = brief ? 2 : 1;
    if(argc <= first) throw std::runtime_error("supply v1/*.json.bin files");
    Flat cpu;
#ifdef ALPHA_UNICORN
    std::cout << "file,trace,address_error,total,state_diff,events,status_only\n";
#else
    std::cout << "file,trace,address_error,total,state_diff,cycle_diff,either_diff\n";
#endif
    for(int i = first; i < argc; ++i) Compare(cpu, argv[i], brief);
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
