// SPDX-License-Identifier: GPL-3.0-or-later
// Optional AlphaSmart experiment with the unmodified Unicorn 2.1.4 API.
#include "machine.h"
#include <unicorn/unicorn.h>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string_view>

namespace standalone {
namespace {
static_assert(UC_API_MAJOR == 2 && UC_API_MINOR == 1 && UC_API_PATCH == 4,
              "This experiment expects Unicorn 2.1.4");
constexpr u32 Matrix = 0x600000;
constexpr u32 FlashBus = 0x1400000;
constexpr u32 StatusCode = 0x800000;
constexpr unsigned ReturnFromException = 0x100;
constexpr int ExceptionNone = -1;

void Check(uc_err error) {
    if(error != UC_ERR_OK) throw std::runtime_error(uc_strerror(error));
}

unsigned BatchSize() {
    const char* value = std::getenv("UNICORN_BATCH");
    if(!value) return 128;
    std::string_view text(value);
    unsigned cycles;
    auto end = text.data() + text.size();
    auto result = std::from_chars(value, end, cycles);
    if(result.ec != std::errc{} || result.ptr != end || cycles > 4096)
        throw std::runtime_error("Expected UNICORN_BATCH in 0..4096");
    return cycles;
}
}

struct Machine::Engine {
    Machine& machine;
    Board& board;
    uc_engine* cpu = nullptr;
    const unsigned batch = BatchSize();
    uint64_t deadline = 0;
    unsigned pending = 0;
    bool clockAccess = false;
    u32 resume = 0;
    bool stopped = false;
    bool yielded = false;
    bool leaveBlock = false;
    int exception = ExceptionNone;
    std::exception_ptr failure;
    unsigned long long blocks = 0, polls = 0, interrupts = 0, starts = 0;
    unsigned long long stops = 0, traps = 0, activeCycles = 0, firstStop = 0;

    struct Port {
        Engine* engine;
        u32 base;

        void ObserveClock(uint64_t offset) const {
            // Neo polls the PLL during startup. A long batch across these
            // accesses can miss a transition and stall the editor restart.
            if(base == RegisterBase && !engine->board.classic && (offset & 0xf00) == 0x200)
                engine->clockAccess = true;
        }
    };
    Port ports[6] = {
        {this, RegisterBase}, {this, Flash}, {this, Matrix},
        {this, Right}, {this, Left}, {this, Usb}
    };

    explicit Engine(Machine& owner) : machine(owner), board(owner.board) {}

    ~Engine() {
        if(!cpu) return;
        uc_close(cpu);
        if(std::getenv("UNICORN_STATS")) {
            std::fprintf(stderr, "blocks=%llu polls=%llu irqs=%llu starts=%llu stops=%llu "
                         "traps=%llu active=%llu first_stop=%llu\n",
                         blocks, polls, interrupts, starts, stops, traps, activeCycles, firstStop);
        }
    }

    u32 Get(int reg) {
        u32 value;
        Check(uc_reg_read(cpu, reg, &value));
        return value;
    }

    void Set(int reg, u32 value) { Check(uc_reg_write(cpu, reg, &value)); }

    static uint64_t Read(uc_engine*, uint64_t offset, unsigned size, void* opaque) {
        auto& port = *static_cast<Port*>(opaque);
        port.ObserveClock(offset);
        auto& bus = port.engine->machine;
        u32 address = port.base + offset;
        if(size == 1) return bus.Fetch<false>(address);
        if(size == 2) return bus.Fetch<true>(address);
        return (u32(bus.Fetch<true>(address)) << 16) | bus.Fetch<true>(address + 2);
    }

    static void Write(uc_engine*, uint64_t offset, unsigned size, uint64_t value, void* opaque) {
        auto& port = *static_cast<Port*>(opaque);
        port.ObserveClock(offset);
        auto& bus = port.engine->machine;
        u32 address = port.base + offset;
        if(size == 1) bus.Store<false>(address, value);
        else if(size == 2) bus.Store<true>(address, value);
        else {
            bus.Store<true>(address, value >> 16);
            bus.Store<true>(address + 2, value);
        }
    }

    // Execute directly from the array. Route flash data through the same
    // command/status and write-enable logic as the other CPU adapters.
    static bool Fill(uc_engine*, uint64_t page, uc_mem_type access, uc_tlb_entry* entry, void* data) {
        auto& self = *static_cast<Engine*>(data);
        bool flash = page >= Flash && page - Flash < self.board.flash.size();
        bool fetch = access == UC_MEM_FETCH;
        entry->paddr = flash && !fetch ? FlashBus + page - Flash : page;
        entry->perms = fetch ? (flash ? UC_PROT_EXEC : UC_PROT_ALL)
                             : uc_prot(UC_PROT_READ | UC_PROT_WRITE);
        return true;
    }

    static void Exception(uc_engine* cpu, unsigned vector, void* data) {
        auto& self = *static_cast<Engine*>(data);
        self.exception = vector;
        uc_emu_stop(cpu);
    }

    unsigned Level() const {
        if(board.vz.active()) {
            for(unsigned level = 6; level; --level) {
                if(board.vz.irq_at_level(level)) return level;
            }
        }
        return 0;
    }

    void Advance(unsigned cycles) {
        activeCycles += cycles;
        board.Advance(cycles);
    }

    void Flush() {
        if(pending) {
            Advance(pending);
            pending = 0;
        }
    }

    bool Poll() {
        ++polls;
        return board.ticks >= deadline || Level();
    }

    // Diagnostic baseline. Charge a fixed average per opcode and sample
    // IRQs every time. Defer any exit to the next safe block boundary.
    static void Instruction(uc_engine* cpu, uint64_t, unsigned, void* data) {
        auto& self = *static_cast<Engine*>(data);
        try {
            self.Advance(12);
            self.leaveBlock |= self.Poll();
        } catch(...) {
            self.failure = std::current_exception();
            uc_emu_stop(cpu);
        }
    }

    // Unicorn has no 68000 cycle counter. Estimate a block's cost from
    // fetched words plus branch overhead. Never leave translated code
    // mid-block, where condition codes may still be in host temporaries.
    static void Block(uc_engine* cpu, uint64_t pc, unsigned size, void* data) {
        auto& self = *static_cast<Engine*>(data);
        try {
            if(self.batch && (self.pending >= self.batch || self.clockAccess)) {
                self.Flush();
                self.clockAccess = false;
                self.leaveBlock = self.Poll();
            }
            if(self.leaveBlock) {
                self.yielded = true;
                self.resume = pc;
                uc_emu_stop(cpu);
                return;
            }
            ++self.blocks;
            if(self.batch) self.pending += size * 3 + 4;
        } catch(...) {
            self.failure = std::current_exception();
            uc_emu_stop(cpu);
        }
    }

    void Start() {
        Check(uc_open(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, &cpu));
        Check(uc_ctl_set_cpu_model(cpu, UC_CPU_M68K_M68000));
        Check(uc_ctl_tlb_mode(cpu, UC_TLB_VIRTUAL));
        Check(uc_mem_map_ptr(cpu, 0, board.ram.size(), UC_PROT_ALL, board.ram.data()));
        Check(uc_mem_map_ptr(cpu, Flash, board.flash.size(), UC_PROT_READ | UC_PROT_EXEC,
                             board.flash.data()));
        for(auto& port : ports) {
            // The AS3000 matrix address is inside Neo flash.
            if(port.base == Matrix && !board.classic) continue;
            if(board.classic && (port.base == Right || port.base == Left || port.base == Usb)) continue;
            bool flash = port.base == Flash;
            Check(uc_mmio_map(cpu, flash ? FlashBus : port.base, flash ? board.flash.size() : 4096,
                              Read, &port, Write, &port));
        }
        const u8 moveSR[] = {0x40, 0xc0}; // MOVE.W SR,D0
        Check(uc_mem_map(cpu, StatusCode, 4096, UC_PROT_EXEC | UC_PROT_READ));
        Check(uc_mem_write(cpu, StatusCode, moveSR, sizeof(moveSR)));
        uc_hook hook;
        Check(uc_hook_add(cpu, &hook, UC_HOOK_TLB_FILL, reinterpret_cast<void*>(Fill), this, 1, 0));
        Check(uc_hook_add(cpu, &hook, UC_HOOK_INTR, reinterpret_cast<void*>(Exception), this, 1, 0));
        Check(uc_hook_add(cpu, &hook, UC_HOOK_BLOCK, reinterpret_cast<void*>(Block),
                          this, 0, StatusCode - 1));
        if(!batch) {
            Check(uc_hook_add(cpu, &hook, UC_HOOK_CODE, reinterpret_cast<void*>(Instruction),
                              this, 0, StatusCode - 1));
        }
        Set(UC_M68K_REG_SR, 0x2700);
        Set(UC_M68K_REG_A7, be32(board.ram.data()));
        resume = be32(board.ram.data() + 4);
    }

    // The 2.1.4 SR getter changes cc_op before evaluating lazy flags.
    // Let a guest MOVE materialize them without modifying the CCR.
    u16 Status() {
        auto saved = Get(UC_M68K_REG_D0);
        Check(uc_emu_start(cpu, StatusCode, StatusCode + 2, 0, 0));
        if(Get(UC_M68K_REG_PC) != StatusCode + 2)
            throw std::runtime_error("Could not sample Unicorn status register");
        auto sr = Get(UC_M68K_REG_D0);
        Set(UC_M68K_REG_D0, saved);
        return sr;
    }

    void CheckStack(u32 sp) {
        if((sp & 1) || sp > board.ram.size() - 6)
            throw std::runtime_error("Invalid 68000 exception stack");
    }

    void Enter(unsigned vector, unsigned irq, u32 pc, u16 sr) {
        unsigned status = (sr & 0x7fff) | 0x2000;
        if(irq) status = (status & ~0x700) | (irq << 8);
        Set(UC_M68K_REG_SR, status);
        auto sp = Get(UC_M68K_REG_A7) - 6;
        CheckStack(sp);
        machine.Store<true>(sp, sr);
        machine.Store<true>(sp + 2, pc >> 16);
        machine.Store<true>(sp + 4, pc);
        Set(UC_M68K_REG_A7, sp);
        resume = be32(board.ram.data() + vector * 4);
        stopped = false;
        Advance(irq ? 44 : 34);
    }

    void Run(uint64_t target) {
        deadline = target;
        while(board.ticks < deadline) {
            if(auto level = Level()) {
                u16 sr = Status();
                if(level > ((sr >> 8) & 7)) {
                    ++interrupts;
                    Enter(board.vz.irq_vector(level), level, resume, sr);
                }
            }
            if(stopped) {
                board.Advance(board.IdleCycles());
                continue;
            }
            exception = ExceptionNone;
            yielded = false;
            leaveBlock = false;
            ++starts;
            Check(uc_emu_start(cpu, resume, 0xffffffff, 0, 0));
            if(failure) std::rethrow_exception(failure);
            Flush();
            if(yielded) continue;
            resume = Get(UC_M68K_REG_PC);
            if(exception == ExceptionNone) {
                if(machine.Fetch<true>(resume - 4) != 0x4e72)
                    throw std::runtime_error("Unexpected Unicorn halt");
                stopped = true;
                if(!stops) firstStop = board.ticks;
                ++stops;
            } else if(exception == ReturnFromException) {
                auto sp = Get(UC_M68K_REG_A7);
                CheckStack(sp);
                resume = be32(board.ram.data() + sp + 2);
                Set(UC_M68K_REG_A7, sp + 6);
                Set(UC_M68K_REG_SR, machine.Fetch<true>(sp));
                Advance(20);
            } else if(exception == 10 || (exception >= 32 && exception < 48)) {
                ++traps;
                Enter(exception, 0, resume + (exception == 10 ? 0 : 2), Status());
            } else {
                throw std::runtime_error("Unsupported Unicorn vector " + std::to_string(exception));
            }
        }
    }
};

Machine::Machine() = default;
Machine::~Machine() = default;
void Machine::Start() {
    engine = std::make_unique<Engine>(*this);
    engine->Start();
}
void Machine::RunUntil(uint64_t end) { engine->Run(end); }
bool Machine::isStopped() { return engine->stopped; }
}
