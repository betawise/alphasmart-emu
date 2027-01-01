-- SPDX-License-Identifier: GPL-3.0-or-later
-- Call the stock System 3.15 discovery service from disposable guest RAM.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local program, devices, stack = 0x30000, 0x30100, 0x38000
local peer = "\x12\x34\x56\x78"
local code = {
    0x4879, 3, 0x0140, 0x4eb9, 0x0043, 0xccba, 0x588f, -- IrdaBegin(&previous_sleep)
    0x42a7, 0x4879, 3, 0x0100, 0x4eb9, 0x0041, 0x54bc, 0x508f, -- IrdaDiscover(devices, NULL)
    0x60fe
}
local done = program + (#code - 1)*2
local started, responded, final = false, false, false
local stream = ""

local function editor_visible()
    if mem:read_u8(0x48be) ~= 15 or mem:read_u16(0x5c72) ~= 12 then return false end
    for index, codepoint in ipairs({97, 98}) do
        for y = 0, 15 do
            for x = 0, 5 do
                local font = mem:read_u8(0x44a38e + codepoint*12 + y//8*6 + x)
                if board.pixel((index-1)*6+x, y) ~= (font >> (y%8) & 1 ~= 0) then return false end
            end
        end
    end
    return true
end

-- IrLAP uses the reflected x^16+x^12+x^5+1 frame check (CRC-16/X-25).
local function fcs(bytes)
    local crc = 0xffff
    for index = 1, #bytes do
        crc = crc ~ bytes:byte(index)
        for _ = 1, 8 do crc = (crc >> 1) ~ ((crc & 1) ~= 0 and 0x8408 or 0) end
    end
    return crc ~ 0xffff
end

local function consume(bytes)
    stream = stream .. bytes
    while true do
        local first = stream:find("\xc0", 1, true)
        local last = first and stream:find("\xc1", first+1, true)
        if not last then return end
        local frame = stream:sub(first+1, last-1):gsub("\x7d(.)", function(byte)
            return string.char(byte:byte() ~ 0x20)
        end)
        stream = stream:sub(last+1)
        assert(#frame >= 16 and frame:sub(1,3) == "\xff\x3f\x01", "expected a discovery XID command")
        assert(fcs(frame:sub(1,-3)) == string.unpack("<I2",frame,-2), "discovery XID frame check")
        assert(frame:sub(8,11) == "\xff\xff\xff\xff", "expected broadcast discovery")
        local slot = frame:byte(13)
        if not responded and slot < 6 then
            -- Broadcast response, our source address, guest destination,
            -- and the command's flags and slot; then version/hint/charset.
            local reply = "\xfe\xbf\x01" .. peer .. frame:sub(4,7) .. frame:sub(12,13)
                .. "\x00\x04\x00Test"
            reply = (reply .. string.pack("<I2",fcs(reply))):gsub("[\xc0\xc1\x7d]", function(byte)
                return "\x7d" .. string.char(byte:byte() ~ 0x20)
            end)
            board.serial(2, "\xff\xff\xff\xff\xc0" .. reply .. "\xc1")
            responded = true
        end
        if slot == 255 then final = true end
    end
end

local function step()
    if not started then
        if not editor_visible() then return end
        started = true
        board.serial(2, 9600)
        for index, word in ipairs(code) do mem:write_u16(program + (index-1)*2, word) end
        cpu.state.SR.value = 0x2000
        cpu.state.SP.value = stack
        cpu.state.PC.value = program
    end
    consume(board.serial(2))
    if cpu.state.PC.value ~= done then return end
    assert(final and responded and cpu.state.D0.value & 255 == 0, "firmware discovery did not complete")
    local count = 0
    for slot = 0, 5 do
        local address = string.pack(">I4",mem:read_u32(devices + slot*6))
        if address == peer or address == peer:reverse() then count = count + 1 end
    end
    assert(count == 1, "firmware did not discover exactly one optical peer")
    print("PASS stock IrDA discovery")
    machine:exit()
end

emu.register_frame_done(function()
    local ok, message = pcall(step)
    if not ok then
        print(message)
        machine:exit()
    end
end)
