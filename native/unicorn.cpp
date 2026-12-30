// SPDX-License-Identifier: GPL-3.0-or-later
// Optional AlphaSmart experiment with the unmodified Unicorn 2.1.4 API.
#include "instrumentation.h"
#include <cstring>
#include <deque>
#include <vector>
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
    uc_context* sample = nullptr;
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

    // Flash workers run on the stack and can move their caller in NOR.
    // Virtual TLB data writes go through a different mapping from fetches,
    // so Unicorn may still have translations for the old code in either.
    std::vector<u8> translatedRam, translatedFlash;

    bool Stale(u32 pc, unsigned size) {
        bool flash = pc >= Flash;
        auto& image = flash ? board.flash : board.ram;
        auto& shadow = flash ? translatedFlash : translatedRam;
        u32 offset = flash ? pc - Flash : pc;
        if(offset >= image.size()) return false;
        if(shadow.empty()) {
            // NOR cannot change before the first command on the flash bus.
            if(flash) return false;
            shadow = image;
        }
        size = std::min<unsigned>(size, image.size() - offset);
        if(!std::memcmp(shadow.data() + offset, image.data() + offset, size))
            return false;
        std::memcpy(shadow.data() + offset, image.data() + offset, size);
        Change(pc, size);
        return true;
    }

    Instrumented* probe = nullptr;
    // Hook userdata must stay valid when a callback adds another tap.
    struct Hook {
        Engine* engine;
        bool write;
        u32 first, last;

        // Dispatch already visits every matching Lua callback. Only the
        // first matching Unicorn hook should report this bus transaction.
        bool First(u32 address) const {
            for(const auto& prior : engine->ranges) {
                if(&prior == this) return true;
                if(write == prior.write && address >= prior.first && address <= prior.last)
                    return false;
            }
            return false;
        }
    };
    std::deque<Hook> ranges;
    struct Execution {
        Engine* engine;
        u32 pc;
        std::function<void()> callback;

        static void Hit(uc_engine*, uint64_t, unsigned, void* data) {
            auto& hook = *static_cast<Execution*>(data);
            auto& engine = *hook.engine;
            auto& probe = *engine.probe;
            if(probe.callbackError) return;
            engine.executing = hook.pc;
            probe.inTap = true;
            probe.writeTap = false;
            try {
                hook.callback();
            } catch(...) {
                probe.callbackError = std::current_exception();
            }
            probe.inTap = false;
            engine.executing.reset();
        }
    };
    std::deque<Execution> executions;
    u32 changedFirst = UINT32_MAX, changedEnd = 0;
    bool hasWriteHook = false, refreshStores = false;
    std::optional<u32> executing;
    std::vector<uint64_t> breaks;
    bool paused = false;

    void Change(u32 address, unsigned size) {
        changedFirst = std::min(changedFirst, address);
        changedEnd = std::max(changedEnd, address + size);
    }

    void Refresh() {
        if(refreshStores) {
            Check(uc_ctl_flush_tb(cpu));
            refreshStores = false;
            changedFirst = UINT32_MAX;
            changedEnd = 0;
        } else if(changedEnd) {
            Check(uc_ctl_remove_cache(cpu, uint64_t(changedFirst), uint64_t(changedEnd)));
            changedFirst = UINT32_MAX;
            changedEnd = 0;
        }
    }

    // Split long transfers into the two 16-bit cycles exposed by Lua.
    u32 Observe(bool write, u32 address, unsigned size, u32 value) {
        if(!probe) return value;
        if(size == 4) {
            auto high = Observe(write, address, 2, value >> 16);
            return (high << 16) | Observe(write, address + 2, 2, value & 65535);
        }
        if(size == 2) return probe->Notify(write, address, value, 0xffff);
        auto data = probe->Notify(write, address & ~1u, (value & 255) * 257,
                                  address & 1 ? 0xff : 0xff00);
        return address & 1 ? data & 255 : data >> 8;
    }

    static void FetchTap(uc_engine*, uint64_t address, unsigned, void* opaque) {
        auto& hook = *static_cast<Hook*>(opaque);
        if(!hook.First(address)) return;
        auto& self = *hook.engine;
        self.executing = address;
        self.Observe(false, address, 2, self.machine.Fetch<true>(address));
        self.executing.reset();
    }

    static void RamTap(uc_engine*, uc_mem_type type, uint64_t address, int size,
                       int64_t value, void* opaque) {
        auto& hook = *static_cast<Hook*>(opaque);
        if(!hook.First(address)) return;
        auto& self = *hook.engine;
        // TCG reports the write before committing a predecrement to A7.
        // Include the destination of the push in the stack high-water mark.
        auto& p = *self.probe;
        if(type == UC_MEM_WRITE) {
            if(p.stack && address >= p.stack->first && address <= p.stack->last)
                p.lowestSP = std::min(p.lowestSP, u32(address));
            // Stack-only writes need no bus splitting or Lua dispatch.
            if(!p.watched[true][address >> 8] && !p.watched[true][(address + size - 1) >> 8]) {
                if(p.stack && address <= p.stack->last && address + size > p.stack->first)
                    p.lowestSP = std::min(p.lowestSP, p.getSP());
                return;
            }
        }
        self.Observe(type == UC_MEM_WRITE, address, size, value);
    }

    // With a memory hook present, Unicorn 2.1.4 synchronizes PC before
    // the MMIO callback. Without it a tap may see the block's entry PC.
    // The MMIO callback itself supplies the data and handles overrides.
    static void Sync(uc_engine*, uc_mem_type, uint64_t, int, int64_t, void*) {}

    void AddProbe(bool write, u32 first, u32 last) {
        for(const auto& prior : ranges) {
            if(write == prior.write && first >= prior.first && last <= prior.last) return;
        }
        // Blocks translated before the first write hook omit its checks.
        // Store instructions may be anywhere, including ROM. Recompile
        // once at the next safe engine boundary, outside the current tap.
        if(write && !hasWriteHook) {
            hasWriteHook = true;
            refreshStores = starts != 0;
        }
        auto& range = ranges.emplace_back(this, write, first, last);
        uc_hook hook;
        if(last >= board.ram.size()) {
            Check(uc_hook_add(cpu, &hook, write ? UC_HOOK_MEM_WRITE : UC_HOOK_MEM_READ,
                              reinterpret_cast<void*>(Sync), this, first, last));
        }
        if(first < board.ram.size()) {
            Check(uc_hook_add(cpu, &hook, write ? UC_HOOK_MEM_WRITE : UC_HOOK_MEM_READ_AFTER,
                              reinterpret_cast<void*>(RamTap), &range, first,
                              std::min<u32>(last, board.ram.size() - 1)));
        }
        if(!write && first < StatusCode) {
            Check(uc_hook_add(cpu, &hook, UC_HOOK_CODE, reinterpret_cast<void*>(FetchTap),
                              &range, first, std::min(last, StatusCode - 1)));
            Change(first, last - first + 1);
        }
    }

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
        if(sample) uc_context_free(sample);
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
        if(size == 1) return port.engine->Observe(false, address, size, bus.Fetch<false>(address));
        if(size == 2) return port.engine->Observe(false, address, size, bus.Fetch<true>(address));
        return port.engine->Observe(false, address, size, (u32(bus.Fetch<true>(address)) << 16) | bus.Fetch<true>(address + 2));
    }

    static void Write(uc_engine*, uint64_t offset, unsigned size, uint64_t value, void* opaque) {
        auto& port = *static_cast<Port*>(opaque);
        port.ObserveClock(offset);
        auto& bus = port.engine->machine;
        u32 address = port.base + offset;
        if(port.base == Flash && port.engine->translatedFlash.empty())
            port.engine->translatedFlash = port.engine->board.flash;
        value = port.engine->Observe(true, address, size, value);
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
        if(board.ticks >= deadline) return true;
        // Long NOR operations hold IPL 7 with a timer pending. Sample the
        // mask without exiting translated execution or changing lazy flags.
        auto level = Level();
        return level && level > ((TapStatus() >> 8) & 7);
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
            if(self.probe) {
                if(!self.breaks.empty() && std::find(self.breaks.begin(), self.breaks.end(), pc) != self.breaks.end())
                    self.paused = true;
                self.leaveBlock |= self.paused || self.probe->callbackError ||
                                   self.probe->exited || self.probe->nextPC.has_value();
            }
            if(!self.leaveBlock && self.Stale(pc, size)) self.leaveBlock = true;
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

    u16 TapStatus() {
        // Never recursively enter the engine in a bus tap. The interrupt
        // mask is available in the saved context even with lazy flags.
        if(!sample) Check(uc_context_alloc(cpu, &sample));
        Check(uc_context_save(cpu, sample));
        u32 value = 0;
        Check(uc_context_reg_read(sample, UC_M68K_REG_SR, &value));
        return value;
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
            if(probe) {
                if(paused || probe->exited || probe->nextPC || probe->callbackError) return;
            }
            Refresh();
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
            if(!breaks.empty()) {
                Check(uc_ctl_exits_enable(cpu));
                Check(uc_ctl_set_exits(cpu, breaks.data(), breaks.size()));
            }
            auto result = uc_emu_start(cpu, resume, 0xffffffff, 0, 0);
            if(!breaks.empty()) Check(uc_ctl_exits_disable(cpu));
            Check(result);
            if(failure) std::rethrow_exception(failure);
            Flush();
            if(yielded) continue;
            resume = Get(UC_M68K_REG_PC);
            if(exception == ExceptionNone) {
                if(!breaks.empty() && std::find(breaks.begin(), breaks.end(), resume) != breaks.end()) {
                    paused = true;
                    return;
                }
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

void Instrumented::Start() {
    auto previous = std::move(engine);
    Machine::Start();
    engine->probe = this;
    if(previous) {
        for(const auto& hook : previous->ranges)
            engine->AddProbe(hook.write, hook.first, hook.last);
        for(auto& hook : previous->executions)
            OnExecute(hook.pc, std::move(hook.callback));
    }
}

u32 Instrumented::ProgramCounter() const {
    if(!engine) return 0;
    if(inTap && engine->executing) return *engine->executing;
    if(inTap) return engine->Get(UC_M68K_REG_PC);
    return engine->resume;
}

u32 Instrumented::getSP() const { return engine->Get(UC_M68K_REG_A7); }

void Instrumented::AddProbe(bool write, u32 first, u32 last) {
    engine->AddProbe(write, first, last);
}

// UC_HOOK_CODE instruments only the translated instruction. A memory
// hook, even one that never fires, also slows unrelated RAM operations.
void Instrumented::OnExecute(u32 pc, std::function<void()> callback) {
    auto& entry = engine->executions.emplace_back(engine.get(), pc, std::move(callback));
    uc_hook hook;
    Check(uc_hook_add(engine->cpu, &hook, UC_HOOK_CODE,
                      reinterpret_cast<void*>(Engine::Execution::Hit), &entry, pc, pc));
    engine->Change(pc, 2);
}

void Instrumented::Invalidate(u32 address, int width) {
    if(engine && address < board.ram.size()) engine->Change(address, width / 8);
}

void Instrumented::Resume(u32 pc) {
    engine->resume = pc;
    engine->stopped = false;
}

u32 Instrumented::Register(std::string_view name, std::optional<u32> value) {
    if(name == "PC" || name == "CURPC") {
        if(value) {
            if(inTap) nextPC = *value;
            else Resume(*value);
        }
        // The compatibility API exposes the prefetched word after STOP
        // as PC, and the actual resume instruction as CURPC.
        return ProgramCounter() + (name == "PC" && !inTap && engine->stopped ? 2 : 0);
    }
    if(name == "SR") {
        if(value) engine->Set(UC_M68K_REG_SR, *value);
        return inTap ? engine->TapStatus() : engine->Status();
    }
    int reg;
    if(name == "SP") reg = UC_M68K_REG_A7;
    else if(name.size() == 2 && name[1] >= '0' && name[1] <= '7' &&
            (name[0] == 'D' || name[0] == 'A')) {
        reg = (name[0] == 'D' ? UC_M68K_REG_D0 : UC_M68K_REG_A0) + name[1] - '0';
    } else throw std::invalid_argument("unknown register");
    if(value) engine->Set(reg, *value);
    return engine->Get(reg);
}

void Instrumented::Run(uint64_t end, std::span<const u32> stops, void (*poll)(Board&)) {
    if(inTap) throw std::logic_error("recursive execution in bus tap");
    if(watch) throw std::logic_error("Unicorn does not support instruction watch stops");
    engine->breaks.assign(stops.begin(), stops.end());
    for(auto pc : stops) engine->Change(pc, 2);
    engine->paused = false;
    while(!exited && board.ticks < end && !engine->paused) {
        if(poll) poll(board);
        engine->Run(poll ? std::min(end, board.ticks + 32) : end);
        if(callbackError) std::rethrow_exception(std::exchange(callbackError, {}));
        if(nextPC) {
            Resume(*nextPC);
            nextPC.reset();
        }
    }
    for(auto pc : stops) engine->Change(pc, 2);
    engine->breaks.clear();
}
}
