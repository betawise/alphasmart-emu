-- SPDX-License-Identifier: GPL-3.0-or-later
-- Disposable MAME replay of the same stock System 3.15 editor check.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local memory = cpu.spaces.program
local lcd = dofile("NeoLCD.lua")
local text = assert(io.open("input.txt")):read("*a")
local frame, index = 0, 1
local phase, key, release = "initialize", nil, 0
local samples, scratch, saved = {}, {}, {}
local code, stack = 0x3ff00, 0x3fe00
local registers = {"D0","D1","D2","D3","D4","D5","D6","D7",
                   "A0","A1","A2","A3","A4","A5","A6","SP","SR"}
local function press(name)
    for row = 0, 15 do
        for _, field in pairs(machine.ioport.ports[":ROW"..row].fields) do
            if field.name:sub(1, #name + 2) == name.." [" then
                key = field
                key:set_value(1)
                release = frame + 6
                return
            end
        end
    end
    error("unmapped key "..name)
end

local function cursor(x, y, mode)
    return memory:read_u16(0x5c72) == x and memory:read_u16(0x5c74) == y
       and memory:read_u8(0x48be) == mode and memory:read_u32(0x5c68) == 0x44af8e
end

local function set_mode(mode)
    memory:write_u16(code, 0xa018)
    memory:write_u16(code + 2, 0x60fe)
    memory:write_u32(stack, code + 2)
    memory:write_u32(stack + 4, mode)
    cpu.state.SR.value = 0x2700
    cpu.state.SP.value = stack
    cpu.state.PC.value = code
end

local function step()
    frame = frame + 1
    assert(frame < 2000, "timeout in "..phase.." at index "..index)
    if key and frame >= release then
        key:clear_value()
        key = nil
    end
    if frame < release + 6 then return end
    local pc = cpu.state.PC.value
    if phase == "initialize" and cursor(138, 48, 12) then
        press("Y")
        phase = "confirm"
    elseif phase == "confirm" and cursor(210, 48, 12) then
        press("Enter")
        phase = "edit"
    elseif phase == "edit" and pc == 0x426758 and cpu.state.CURPC.value == 0x426756
        and cursor((index - 1) * 6, 0, 15) then
        if index <= #text then
            local ch = text:sub(index, index)
            press(ch == " " and "Space" or ch:upper())
            index = index + 1
        else
            for i = 1, #text do
                assert(memory:read_u8(0x1529c + i - 1) == text:byte(i), "document RAM")
            end
            for _, name in ipairs(registers) do saved[name] = cpu.state[name].value end
            for i = 0, 4095 do scratch[i] = memory:read_u8(0x3f000 + i) end
            set_mode(12)
            phase = "hide"
        end
    elseif phase == "hide" or phase == "restore" then
        assert(pc == code + 2 or pc == code + 4, "cursor call failed")
        if phase == "hide" then
            assert(cursor(#text * 6, 0, 12))
            phase = "capture"
        else
            assert(cursor(#text * 6, 0, 15))
            for i = 0, 4095 do memory:write_u8(0x3f000 + i, scratch[i]) end
            for _, name in ipairs(registers) do cpu.state[name].value = saved[name] end
            cpu.state.PC.value = 0x426752
            lcd.save("mame.lcd.json", samples)
            machine:exit()
        end
    elseif phase == "capture" then
        assert(cursor(#text * 6, 0, 12))
        lcd.refresh()
        samples[#samples + 1] = lcd.frame()
        if #samples == 3 then
            set_mode(15)
            phase = "restore"
        end
    end
end

emu.register_frame_done(function()
    local ok, err = pcall(step)
    if not ok then
        print("FAIL", err)
        machine:exit()
    end
end)
