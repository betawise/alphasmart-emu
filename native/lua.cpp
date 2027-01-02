// SPDX-License-Identifier: GPL-3.0-or-later
// Headless board instrumentation. Only run trusted local test scripts.
#include "instrumentation.h"
#include "files.h"
#include "socket.h"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#include <algorithm>
#include <span>
#include <vector>
#include <memory>
#include <string_view>
#include <cstdio>

using namespace standalone;

struct Probe : Instrumented {
    lua_State* lua;
    struct Tap {
        u32 first, last;
        int callback;
    };
    std::vector<Tap> taps[2];
    u16 Dispatch(bool writing, u32 address, u16 data, u16 mask) const override {
        const auto& list = taps[writing];
        for(size_t i = 0, count = list.size(); i < count; ++i) {
            auto tap = list[i];
            if(address > tap.last || address + 1 < tap.first || tap.callback == LUA_NOREF) continue;
            lua_rawgeti(lua, LUA_REGISTRYINDEX, tap.callback);
            lua_pushinteger(lua, address);
            lua_pushinteger(lua, data);
            lua_pushinteger(lua, mask);
            if(lua_pcall(lua, 3, 1, 0)) throw std::runtime_error(lua_tostring(lua,-1));
            if(lua_isinteger(lua,-1)) data = lua_tointeger(lua,-1);
            lua_pop(lua,1);
        }
        return data;
    }
};

static UsbSocket transport;
static Probe cpu;
static auto& board = cpu.board;

static int Load(lua_State* L) {
    // String IDs are the public API. Retain the old bool/arg9 calling
    // convention only for the MAME-compatibility adapter.
    auto model = lua_type(L,1) == LUA_TSTRING ? ParseModel(lua_tostring(L,1))
        : lua_toboolean(L,1) ? Model::AS3000 : lua_toboolean(L,9) ? Model::Neo : Model::Neo2;
    bool classic = !IsNeo(model);
    Media media{model, {}, {}, 0};
    if(lua_isstring(L,2)) {
        media.flash = ReadFile(lua_tostring(L,2));
        if(lua_isstring(L,6)) {
            auto image = ReadFile(lua_tostring(L,6));
            auto pos = AppletPosition(media.model,media.flash,image);
            std::copy(image.begin(),image.end(),media.flash.begin()+pos);
        }
    } else {
        media = Assemble(media.model, ReadFile(luaL_checkstring(L,4)),
                         ReadFile(luaL_checkstring(L,5)), lua_isstring(L,6) ? ReadFile(lua_tostring(L,6)) : Bytes{},
                         classic ? ReadFile(luaL_checkstring(L,7)) : Bytes{});
    }
    if(media.flash.size() != FlashSize(media.model)) return luaL_error(L,"flash geometry");
    if(lua_isstring(L,3)) {
        Storage storage{media.flash,ReadFile(lua_tostring(L,3))};
        if(classic && storage.ram.size()==0x40000)
            for(size_t i=0;i<storage.ram.size();i+=2) std::swap(storage.ram[i],storage.ram[i+1]);
        board.Load(media,&storage);
    } else {
        board.Load(media);
    }
#ifdef ALPHA_UNICORN
    cpu.Start();
#else
    // Keep the original initialization sequence so GCC 12 also preserves
    // the layout of the default executable, including cold exception paths.
    cpu.setModel(moira::CPUModel::M68000);
    cpu.reset();
#endif
    if(lua_isinteger(L,8)) transport.Open(board,lua_tointeger(L,8));
    return 0;
}

// The AS3000 service-key fixture resets with the chord held. Preserve
// physical contacts, NVRAM, flash and the host's monotonic time base.
static int Reset(lua_State* L) {
    if(!board.classic || cpu.inTap || board.ez.d11.vbus)
        return luaL_error(L, "reset requires an offline AS3000 at a frame boundary");
    Board fresh;
    fresh.model = Model::AS3000;
    fresh.classic = true;
    fresh.ram = std::move(board.ram);
    fresh.flash = std::move(board.flash);
    fresh.ez.font = std::move(board.ez.font);
    fresh.keys = board.keys;
    fresh.ticks = board.ticks;
    board = std::move(fresh);
    board.UpdateKeys(false);
    cpu.Restart();
    return 0;
}

static int StorageData(lua_State* L) {
    if(lua_toboolean(L,1)) {
        Bytes bytes = board.ram;
        if(board.classic)
            for(size_t i=0;i<bytes.size();i+=2) std::swap(bytes[i],bytes[i+1]);
        lua_pushlstring(L,reinterpret_cast<const char*>(bytes.data()),bytes.size());
    } else {
        lua_pushlstring(L,reinterpret_cast<const char*>(board.flash.data()),board.flash.size());
    }
    return 1;
}

static int Printer(lua_State* L) {
    if(board.classic) return luaL_error(L,"USB printing requires Neo or Neo2");
    if(lua_isboolean(L,1)) board.usb.AttachPrinter(lua_toboolean(L,1));
    auto bytes = board.usb.printer.Output();
    lua_pushlstring(L,bytes.empty() ? "" : reinterpret_cast<const char*>(bytes.data()),bytes.size());
    return 1;
}

static int Serial(lua_State* L) {
    if(board.classic) return luaL_error(L, "Serial peers require Neo or Neo2");
    auto channel = luaL_checkinteger(L, 1);
    luaL_argcheck(L, channel == 1 || channel == 2, 1, "expected UART 1 or 2");
    auto& uart = board.uart[channel-1];
    uart.SetClock(board.ClockHz());
    if(lua_isinteger(L, 2)) {
        auto baud = lua_tointeger(L, 2);
        auto bits = luaL_optinteger(L, 4, 8);
        std::string_view parity = luaL_optstring(L, 5, "none");
        luaL_argcheck(L, baud >= 0 && baud <= 115200, 2, "expected a baud rate of 0–115200");
        luaL_argcheck(L, bits == 7 || bits == 8, 4, "expected 7 or 8 data bits");
        luaL_argcheck(L, parity == "none" || parity == "odd" || parity == "even", 5, "invalid parity");
        bool sir = lua_isnoneornil(L, 3) ? channel == 2 : lua_toboolean(L, 3);
        uart.Attach(baud, sir, bits, parity != "none", parity == "odd");
    } else if(!lua_isnoneornil(L, 2)) {
        size_t size;
        auto* data = luaL_checklstring(L, 2, &size);
        uart.Queue({reinterpret_cast<const uint8_t*>(data), size});
    }
    board.UpdateUartInterrupt(channel-1);
    auto output = uart.TakeOutput();
    lua_pushlstring(L, output.empty() ? "" : reinterpret_cast<const char*>(output.data()), output.size());
    return 1;
}

static int Register(lua_State* L) {
    std::string_view name = luaL_checkstring(L,1);
    std::optional<u32> value;
    if(lua_gettop(L) > 1) value = luaL_checkinteger(L, 2);
    try {
        lua_pushinteger(L, cpu.Register(name, value));
    } catch(const std::invalid_argument&) {
        return luaL_error(L, "unknown register");
    }
    return 1;
}

static int Memory(lua_State* L) {
    u32 address = luaL_checkinteger(L, 1);
    int width = luaL_checkinteger(L, 2);
    if(width != 8 && width != 16 && width != 32) return luaL_error(L, "invalid width");
    if(lua_gettop(L) > 2) {
        cpu.Memory(address, width, luaL_checkinteger(L, 3));
        return 0;
    }
    lua_pushinteger(L, cpu.Memory(address, width));
    return 1;
}

static int Stack(lua_State* L) {
    if(lua_gettop(L)) {
        u32 first = luaL_checkinteger(L, 1), last = luaL_checkinteger(L, 2);
        if(first > last) return luaL_error(L, "invalid stack range");
        cpu.BeginStack(first, last);
        return 0;
    }
    if(!cpu.stack) return luaL_error(L, "stack monitor inactive");
    cpu.stack.reset();
    lua_pushinteger(L, cpu.lowestSP);
    return 1;
}

static int Watch(lua_State* L) {
    if(lua_gettop(L)) {
        u32 first = luaL_checkinteger(L, 2), last = luaL_checkinteger(L, 3);
        if(first > last) return luaL_error(L, "invalid watch range");
        cpu.Watch(lua_toboolean(L, 1), first, last);
        return 0;
    }
    cpu.watch.reset();
    if(!cpu.hit) return 0;
    lua_pushinteger(L, cpu.hit->address);
    lua_pushinteger(L, cpu.hit->data);
    lua_pushinteger(L, cpu.hit->mask);
    return 3;
}

#ifdef ALPHA_UNICORN
// Execution observers live for the entire disposable Lua session.
static int OnExecute(lua_State* L) {
    auto pc = luaL_checkinteger(L, 1);
    if(pc < 0 || pc >= 0x800000 || (pc & 1)) return luaL_error(L, "invalid execution address");
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    cpu.OnExecute(pc, [ref] {
        auto L = cpu.lua;
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        if(lua_pcall(L, 0, 0, 0)) throw std::runtime_error(lua_tostring(L, -1));
    });
    return 0;
}
#endif

static int Tap(lua_State* L) {
    bool write = lua_toboolean(L,1);
    auto& list = cpu.taps[write];
    u32 first = luaL_checkinteger(L,2);
    if(lua_gettop(L)==2) {
        auto& ref = list.at(first).callback;
        luaL_unref(L,LUA_REGISTRYINDEX,ref);
        ref = LUA_NOREF;
        return 0;
    }
    u32 last = luaL_checkinteger(L,3);
    luaL_checktype(L,4,LUA_TFUNCTION);
    list.push_back({first,last,luaL_ref(L,LUA_REGISTRYINDEX)});
    cpu.MarkTap(write, first, last);
    lua_pushinteger(L,list.size()-1);
    return 1;
}

static int Display(lua_State* L) {
    unsigned i = luaL_checkinteger(L,1);
    if(i>1) return luaL_error(L,"bad display index");
    const auto& lcd = board.lcd[i];
    auto push = [L](const auto& bytes) {
        lua_pushlstring(L,reinterpret_cast<const char*>(bytes.data()),bytes.size());
    };
    if(board.classic) {
        const auto& chip = board.ez.lcd[i];
        push(chip.text);
        push(chip.custom);
        lua_pushinteger(L,chip.enabled);
        lua_pushinteger(L,chip.cursor);
        lua_pushinteger(L,chip.blink);
        lua_pushinteger(L,chip.shift);
        return 6;
    }
    push(lcd.ram);
    for(int value : std::initializer_list<int>{lcd.start,lcd.on,lcd.adc,lcd.flip,lcd.reverse,lcd.all})
        lua_pushinteger(L,value);
    return 7;
}

static int Pixel(lua_State* L) {
    unsigned x = luaL_checkinteger(L,1), y = luaL_checkinteger(L,2);
    if(board.classic || x >= 264 || y >= 65) return luaL_error(L,"invalid Neo pixel");
    lua_pushboolean(L,board.lcd[x/132].Pixel(x%132,y));
    return 1;
}

static int Key(lua_State* L) {
    unsigned row = luaL_checkinteger(L,1);
    unsigned mask = luaL_checkinteger(L,2);
    auto& bits = board.keys.rows.at(row);
    if(lua_toboolean(L,3)) bits &= ~mask;
    else bits |= mask;
    board.UpdateKeys(true);
    return 0;
}

// Return from Run after the tapped bus operation commits. Both CPU
// adapters already honor exited at their next safe execution boundary.
static bool pauseRequested = false;

static int Pause(lua_State* L) {
    if(!cpu.inTap || !cpu.writeTap || cpu.exited)
        return luaL_error(L, "pause requires a running write tap");
    pauseRequested = true;
    cpu.exited = true;
    return 0;
}

static int Exit(lua_State*) {
    pauseRequested = false;
    cpu.exited = true;
    return 0;
}

static uint64_t nextPoll = 0;

static void Poll(Board& board) {
    if(board.ticks >= nextPoll) {
        transport.Poll(board);
        nextPoll = board.ticks + 32;
    }
}

static int Run(lua_State* L) {
    auto target = luaL_optinteger(L,1,0);
    if(target < 0) return luaL_error(L, "negative clock deadline");
    if(!target) {
        lua_pushinteger(L, board.ticks);
        return 1;
    }
    if(cpu.inTap) return luaL_error(L, "recursive execution in bus tap");
    // An optional PC list stops at the same instruction boundary that CURPC
    // exposes. Never redirect execution or suppress a peripheral clock.
    int count = lua_gettop(L) - 1;
    if(count > 0) {
        for(int i = 0; i < count; ++i) {
            if(uint64_t(luaL_checkinteger(L, i+2)) > UINT32_MAX)
                return luaL_error(L, "invalid program counter");
        }
        std::vector<u32> stops(count);
        for(int i = 0; i < count; ++i) stops[i] = lua_tointeger(L, i+2);
        cpu.Run(target, stops, Poll);
    } else {
        cpu.Run(target, {}, Poll);
    }
    if(pauseRequested) {
        pauseRequested = false;
        cpu.exited = false;
    }
    lua_pushinteger(L,board.ticks);
    return 1;
}

int main(int argc,char** argv) try {
    if(argc<2) return 2;
    std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
    auto L = cpu.lua = state.get();
    luaL_openlibs(L);
    const luaL_Reg api[] = {{"pause",Pause},{"exit",Exit},{"reset",Reset},{"load",Load},{"storage",StorageData},{"printer",Printer},{"serial",Serial},{"register",Register},{"memory",Memory},
        {"pixel",Pixel},{"display",Display},{"tap",Tap},{"key",Key},{"stack",Stack},{"watch",Watch},{"run",Run},{nullptr,nullptr}};
    luaL_newlib(L,api);
#ifdef ALPHA_UNICORN
    lua_pushcfunction(L, OnExecute);
    lua_setfield(L, -2, "on_execute");
#endif
    lua_setglobal(L,"board");
    lua_newtable(L);
    for(int i=1;i<argc;++i) {
        lua_pushstring(L,argv[i]);
        lua_rawseti(L,-2,i-1);
    }
    lua_setglobal(L,"arg");
    if(luaL_dofile(L,argv[1])) throw std::runtime_error(lua_tostring(L,-1));
    return 0;
} catch(const std::exception& e) {
    fprintf(stderr,"Lua board test failed at PC=%08x: %s\n",cpu.ProgramCounter(),e.what());
    return 1;
}
