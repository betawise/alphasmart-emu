-- SPDX-License-Identifier: GPL-3.0-or-later
-- Exercise the stock applet installed on another emulator's board.
local machine = manager.machine
local mem = machine.devices[":maincpu"].spaces.program
local neo = machine.system.name == "asmaneo2"
local document = neo and 0x1529c or 0x4758
local selection = neo and 0x3ebf or 0x3e2d
local tape = neo and 0x7c520 or 0x3c538
local result = "123-45 =                  78"
local function matches(address, text)
    for i = 1, #text do
        if mem:read_u8(address+i-1) ~= text:byte(i) then return false end
    end
    return true
end

local function line(index)
    local device = machine.devices[":ks0066_"..(index // 2)]
    return emu.item(device.items["0/m_ddram"]):read_block((index % 2)*64,40)
end

local function ready()
    if not matches(document, "ab"..string.char(167)) then return false end
    if not neo then return line(0):sub(1,2) == "ab" end
    return mem:read_u16(0x5c72) == 12 and mem:read_u16(0x5c74) == 0
        and mem:read_u8(0x48be) == 15
end

-- Row and column pairs for Applets, Down, Return, Escape, 123-45, Return.
local contacts = {{6,4},{5,1},{9,6},{4,7},{12,5},{11,5},{10,5},{3,4},{13,5},{13,4},{9,6}}
local function press(pair)
    local prefix = neo and ":ROW" or ":COL."
    for _, field in pairs(machine.ioport.ports[prefix..pair[1]].fields) do
        if field.mask == 1 << pair[2] then
            field:set_value(1)
            return field
        end
    end
    error("missing key")
end

local frame, stage, release, key = 0, 1, 0, nil
local function step()
    frame = frame + 1
    assert(frame < 1800, "timeout at key "..stage)
    if key and frame >= release then
        key:clear_value()
        key = nil
    end
    if frame < release + 9 then return end
    if stage == 1 and not ready() then return end
    if stage == 2 and not neo and not line(2):find("Calculator 3.01",1,true) then return end
    if stage == 3 and mem:read_u8(selection) ~= 2 then return end
    if stage == 4 and not neo and not line(0):find("Calculator",1,true) then return end
    if stage == 5 and not neo and not line(3):find("esc to exit",1,true) then return end
    if stage > #contacts then
        if not matches(tape,result) then return end
        if not neo and line(2):sub(1,#result) ~= result then return end
        print("PASS Calculator restart")
        machine:exit()
        return
    end
    key = press(contacts[stage])
    stage = stage + 1
    release = frame + 7
end

emu.register_frame_done(function()
    local ok, reason = pcall(step)
    if not ok then print(reason) machine:exit() end
end)
