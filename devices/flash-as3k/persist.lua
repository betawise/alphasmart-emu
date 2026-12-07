-- license:BSD-3-Clause
-- AS3000 applet persistence check, run twice by flashtest.py with the same
-- flash NVRAM: first with the applet mounted in the SmartApplet slot, then
-- without it and with fresh SRAM. Both runs must boot the firmware, find the
-- applet header in flash and launch the applet from the Applets menu.
-- Key flow as betawise tests/mame/asma3k/asma3k.lua: "y" answers the backup
-- battery prompt, Return restarts, Return selects the applet.
local machine = manager.machine
local mem = machine.devices[":maincpu"].spaces["program"]
local FLASH = 0x400000
local frame = 0

local function lcd()
    local rows = {}
    local ascii = { [0] = "g", [1] = "y", [2] = "p", [3] = "q", [0xda] = "\\", [0xd5] = "~" }
    for _, tag in ipairs({ ":ks0066_0", ":ks0066_1" }) do
        local ddram = emu.item(machine.devices[tag].items["0/m_ddram"])
        for _, at in ipairs({ 0, 0x40 }) do
            rows[#rows + 1] = (ddram:read_block(at, 40):gsub(".", function(c) return ascii[c:byte()] or c end))
        end
    end
    return table.concat(rows, "\n")
end

local function applets()             -- walk the applet headers from the first applet slot
    local found, at = {}, 0x8000
    while at < 0xc0000 and mem:read_u32(FLASH + at) == 0xc0ffeead do
        local size = mem:read_u32(FLASH + at + 4)
        found[#found + 1] = string.format("%04X@%06X", mem:read_u16(FLASH + at + 0x14), FLASH + at)
        if size == 0 then break end
        at = at + size
    end
    return found
end

local keys = { [60] = "y", [200] = "\r", [450] = "\r" }
emu.register_frame_done(function()
    frame = frame + 1
    if keys[frame] then machine.natkeyboard:post(keys[frame]) end
    if frame ~= 530 then return end
    local list = table.concat(applets(), " ")
    local screen = lcd()
    print("APPLETS " .. list)
    print("LCD " .. (screen:gsub("\n", " | ")))
    local ok = list:find(applet_id, 1, true) ~= nil and screen:find(expected_text, 1, true) ~= nil
    machine.video:snapshot()
    print((ok and "PASS " or "FAIL ") .. test_case)
    machine:exit()
end)
