// SPDX-License-Identifier: GPL-3.0-or-later
// Headless board instrumentation. Only run trusted local test scripts.
#include "machine.h"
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

struct Probe : Machine {
    lua_State* lua;
    mutable bool inTap = false, writeTap = false;
    bool exited = false;
    std::optional<u32> nextPC;
    struct Tap {
        u32 first, last;
        int callback;
    };
    std::vector<Tap> taps[2];
    // Page filter keeps unrelated instruction fetches out of Lua.
    std::array<std::array<bool, 65536>, 2> watched{};
    u16 Notify(bool writing, u32 address, u16 data, u16 mask) const {
        if(!watched[writing][(address >> 8) & 65535]) return data;
        return NotifyWatched(writing, address, data, mask);
    }

    u16 NotifyWatched(bool writing, u32 address, u16 data, u16 mask) const {
        const auto& list = taps[writing];
        for(size_t i = 0, count = list.size(); i < count; ++i) {
            auto tap = list[i];
            if(address > tap.last || address + 1 < tap.first || tap.callback == LUA_NOREF) continue;
            lua_rawgeti(lua, LUA_REGISTRYINDEX, tap.callback);
            lua_pushinteger(lua, address);
            lua_pushinteger(lua, data);
            lua_pushinteger(lua, mask);
            inTap = true;
            writeTap = writing;
            if(lua_pcall(lua, 3, 1, 0)) throw std::runtime_error(lua_tostring(lua,-1));
            inTap = false;
            if(lua_isinteger(lua,-1)) data = lua_tointeger(lua,-1);
            lua_pop(lua,1);
        }
        return data;
    }
    u16 read16(u32 a) const override {
        auto v = Fetch<true>(a);
        return Notify(false,a,v,65535);
    }
    u8 read8(u32 a) const override {
        u8 v = Fetch<false>(a);
        auto data = Notify(false,a & ~1u,v * 257,a%2 ? 255 : 65280);
        return a%2 ? data : data>>8;
    }
    void write16(u32 a,u16 v) const override {
        Store<true>(a,Notify(true,a,v,65535));
    }
    void write8(u32 a,u8 v) const override {
        auto data = Notify(true,a & ~1u,v * 257,a%2 ? 255 : 65280);
        Store<false>(a,a%2 ? data : data>>8);
    }
    void Resume(u32 pc) {
        flags &= ~moira::State::STOPPED;
        jump(pc);
    }
};

static UsbSocket transport;
static Probe cpu;
static auto& board = cpu.board;

static int Load(lua_State* L) {
    auto classic = lua_toboolean(L,1);
    Media media{classic ? Model::AS3000 : Model::Neo, {}, {}, 0};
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
    if(media.flash.size() != (classic ? 0x100000 : lua_toboolean(L,9) ? 0x200000 : 0x400000)) return luaL_error(L,"flash geometry");
    if(lua_isstring(L,3)) {
        Storage storage{media.flash,ReadFile(lua_tostring(L,3))};
        if(classic && storage.ram.size()==0x40000)
            for(size_t i=0;i<storage.ram.size();i+=2) std::swap(storage.ram[i],storage.ram[i+1]);
        board.Load(media,&storage);
    } else {
        board.Load(media);
    }
    cpu.setModel(moira::CPUModel::M68000);
    cpu.reset();
    if(lua_isinteger(L,8)) transport.Open(board,lua_tointeger(L,8));
    return 0;
}

// The AS3000 service-key fixture resets with the chord held. Preserve
// physical contacts, NVRAM, flash and the host's monotonic time base.
static int Reset(lua_State* L) {
    if(!board.classic || cpu.inTap || board.ez.d11.vbus)
        return luaL_error(L, "reset requires an offline AS3000 at a frame boundary");
    Board fresh;
    fresh.classic = true;
    fresh.ram = std::move(board.ram);
    fresh.flash = std::move(board.flash);
    fresh.ez.font = std::move(board.ez.font);
    fresh.keys = board.keys;
    fresh.ticks = board.ticks;
    board = std::move(fresh);
    board.UpdateKeys(false);
    cpu.setIPL(0);
    cpu.reset();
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

static int Register(lua_State* L) {
    std::string_view name = luaL_checkstring(L,1);
    bool write = lua_gettop(L)>1;
    u32 v = write ? luaL_checkinteger(L,2) : 0;
    if(name=="PC" || name=="CURPC") {
        if(write) {
            // Changing the queue inside a bus callback corrupts the
            // instruction which owns that access. Finish its bus cycles.
            if(cpu.inTap) cpu.nextPC = v;
            else cpu.Resume(v);
        }
        // MAME exposes the prefetched word as PC at a STOP boundary.
        // Reads can prefetch a branch target while PC0 still names the branch.
        // For stack writes the test needs the instruction issuing the write.
        v = cpu.inTap && cpu.writeTap ? cpu.getPC0() : cpu.getPC() + (name=="PC" && cpu.isStopped() ? 2 : 0);
    } else if(name=="SR") {
        if(write) cpu.setSR(v);
        v = cpu.getSR();
    } else if(name=="SP") {
        if(write) cpu.setSP(v);
        v = cpu.getSP();
    } else if(name.size()==2 && name[1]>='0' && name[1]<='7' && (name[0]=='D'||name[0]=='A')) {
        int n = name[1]-'0';
        if(name[0]=='D') {
            if(write) cpu.setD(n,v);
            v = cpu.getD(n);
        } else {
            if(write) cpu.setA(n,v);
            v = cpu.getA(n);
        }
    } else return luaL_error(L,"unknown register");
    lua_pushinteger(L,v);
    return 1;
}

static int Memory(lua_State* L) {
    u32 address = luaL_checkinteger(L,1);
    int width = luaL_checkinteger(L,2);
    if(width!=8 && width!=16 && width!=32) return luaL_error(L,"invalid width");
    if(lua_gettop(L)>2) {
        u32 data = luaL_checkinteger(L,3);
        if(width==8) cpu.Store<false>(address,data);
        else {
            if(width==32) cpu.Store<true>(address,data>>16);
            cpu.Store<true>(address+(width==32 ? 2:0),data);
        }
        return 0;
    }
    u32 data = width==8 ? u8(cpu.Fetch<false>(address)) : cpu.Fetch<true>(address);
    if(width==32) data = (data<<16) | cpu.Fetch<true>(address+2);
    lua_pushinteger(L,data);
    return 1;
}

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
    for(u32 p=first>>8;p<=last>>8;++p) cpu.watched[write][p&65535]=true;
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

static int Exit(lua_State*) {
    cpu.exited = true;
    return 0;
}

static uint64_t nextPoll = 0;

template<bool watch>
static void AdvanceUntil(uint64_t target, std::span<const u32> stops = {}) {
    while(!cpu.exited && board.ticks < target) {
        if constexpr(watch) {
            if(std::find(stops.begin(), stops.end(), cpu.getPC()) != stops.end()) break;
        }
        if(board.ticks >= nextPoll) {
            transport.Poll(board);
            nextPoll = board.ticks + 32;
        }
        cpu.Step();
        if(cpu.nextPC) {
            cpu.Resume(*cpu.nextPC);
            cpu.nextPC.reset();
        }
    }
}

static int Run(lua_State* L) {
    auto target = luaL_optinteger(L,1,0);
    if(target < 0) return luaL_error(L, "negative clock deadline");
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
        AdvanceUntil<true>(target, stops);
    } else {
        AdvanceUntil<false>(target);
    }
    lua_pushinteger(L,board.ticks);
    return 1;
}

int main(int argc,char** argv) try {
    if(argc<2) return 2;
    std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
    auto L = cpu.lua = state.get();
    luaL_openlibs(L);
    const luaL_Reg api[] = {{"exit",Exit},{"reset",Reset},{"load",Load},{"storage",StorageData},{"register",Register},{"memory",Memory},
        {"pixel",Pixel},{"display",Display},{"tap",Tap},{"key",Key},{"run",Run},{nullptr,nullptr}};
    luaL_newlib(L,api);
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
    fprintf(stderr,"Lua board test failed at PC=%08x: %s\n",cpu.getPC(),e.what());
    return 1;
}
