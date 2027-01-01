-- SPDX-FileCopyrightText: 2026 Alpaxo Systems
-- SPDX-License-Identifier: BSD-3-Clause
-- Probe the board at reset before the mismatched updater starts.
local machine = manager.machine
local mem = machine.devices[":maincpu"].spaces.program
local revision = mem:read_u16(0x00400414)
local usb = 0x02000000
if machine.system.name == "asmaneo" then
    assert(revision == 0x0105, "Expected saved 2012 SmallROM on Neo 1")
    mem:write_u16(usb + 6, 0xb5) -- ISP1161 Read Chip ID
    assert(mem:read_u16(usb + 4) == 0x6123, "Expected ISP1161 on Neo 1")
else
    assert(machine.system.name == "asmaneo2")
    assert(revision == 0, "Expected saved 2005 SmallROM on Neo 2")
    local id = mem:read_u16(usb + 0x70) | (mem:read_u16(usb + 0x72) << 16)
    assert(id == 0x00176320, "Expected ISP1763 on Neo 2")
end
assert(io.open("controller-ok", "w")):close()
print("PASS " .. machine.system.name .. " USB controller with swapped SmallROM")
machine:exit()
