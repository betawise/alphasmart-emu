-- SPDX-FileCopyrightText: 2026 Alpaxo Systems
-- SPDX-License-Identifier: BSD-3-Clause
-- Exercise both byte lanes through the EZ328 program-space map.
local frame_subscription
frame_subscription = emu.add_machine_frame_notifier(function()
    frame_subscription:unsubscribe()
    local mem = manager.machine.devices[":maincpu"].spaces["program"]
    local passed = true

    local function check(address, operation, expected)
        local actual = mem:read_u16(address)
        if actual ~= expected then
            print(string.format("%08x %s: expected %04x, got %04x",
                                address, operation, expected, actual))
            passed = false
        end
    end

    for address = 0xfffff110, 0xfffff116, 2 do
        local saved = mem:read_u16(address)
        mem:write_u16(address, 0x1234)
        check(address, "word write", 0x1234)
        mem:write_u8(address, 0x56)
        check(address, "high-byte write", 0x5634)
        mem:write_u8(address + 1, 0x78)
        check(address, "low-byte write", 0x5678)
        mem:write_u16(address, saved)
    end

    print(passed and "PASS EZ328 chip-select writes" or "FAIL EZ328 chip-select writes")
    manager.machine:exit()
end)
