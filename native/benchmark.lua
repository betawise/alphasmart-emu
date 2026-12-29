-- SPDX-License-Identifier: GPL-3.0-or-later
-- Run in a disposable MAME directory using benchmark.py.
local machine = manager.machine
local mem = machine.devices[":maincpu"].spaces.program
local neo = machine.system.name == "asmaneo2"
local doc = neo and 0x1529c or 0x4758
local port = machine.ioport.ports[neo and ":ROW10" or ":COL.10"]
local key
for _, field in pairs(port.fields) do
    if field.mask == 0x40 then key = field end
end

local function check(count)
    local expected = "ab"..string.rep("c", count)..string.char(0xa7)
    for i = 1, #expected do
        assert(mem:read_u8(doc + i - 1) == expected:byte(i), "benchmark document mismatch")
    end
end

local count, held = 0, false
emu.register_frame_done(function()
    local t = machine.time:as_double()
    if count == 30 and t >= 29.9 then
        check(count)
        print("Verified 30 keystrokes")
        count = 31
    elseif count < 30 then
        local start = 8 + count / 2
        if held and t >= start + 0.1 then
            key:clear_value()
            count, held = count + 1, false
        elseif not held and t >= start then
            check(count)
            key:set_value(1)
            held = true
        end
    end
end)
