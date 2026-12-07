-- license:BSD-3-Clause
-- AS3000 flash device check (Micron MT28F008B3 bottom boot on CSA).
--
-- The firmware boots with a SmartApplet mounted (the battery prompt polls with
-- interrupts masked) and is then parked: every exception vector in RAM is
-- pointed at a "bra.s *" loop inside the vector table, so the next interrupt
-- leaves the CPU spinning in RAM. The idle firmware sleeps in STOP, so a key
-- press supplies that interrupt. The script then drives the flash command interface directly
-- through the CPU address space. Expected values come from the Micron
-- MT28F008B3 datasheet: ID 89h/99h with only A0 decoded, map C bottom boot
-- erase blocks, and NOR programming that can only clear bits.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces["program"]
local FLASH = 0x400000
local LOOP = 0x3f0              -- vector 252 slot, unused on the EZ328

local results, failures = {}, 0
local function check(name, ok, detail)
    results[#results + 1] = name
    if not ok then failures = failures + 1 end
    print(string.format("CHECK %s %s%s", ok and "PASS" or "FAIL", name, detail and (" " .. detail) or ""))
end
local function cmd(offset, value) mem:write_u8(FLASH + offset, value) end
local function rd(offset) return mem:read_u8(FLASH + offset) end
local function hex(v) return string.format("%02X", v) end

-- Erase blocks per map C, with one address inside and the neighbours outside.
local blocks = {
    { name = "boot16k",  base = 0x00000, size = 0x04000, inside = 0x02000 },
    { name = "param8k1", base = 0x04000, size = 0x02000, inside = 0x05000 },
    { name = "param8k2", base = 0x06000, size = 0x02000, inside = 0x07fff },
    { name = "main96k",  base = 0x08000, size = 0x18000, inside = 0x1f000 },
    { name = "main128k", base = 0x20000, size = 0x20000, inside = 0x30000 },
    { name = "last128k", base = 0xe0000, size = 0x20000, inside = 0xfffff },
}

-- Steps run one per frame; a step returns true when finished, false to retry.
local steps, step, frame, wait_from = {}, 1, 0, nil
local function add(fn) steps[#steps + 1] = fn end

local parked = 0
add(function()                    -- install the RAM loop and redirect all vectors
    mem:write_u16(LOOP, 0x60fe)
    for vector = 2, 255 do
        if vector * 4 ~= LOOP then mem:write_u32(vector * 4, LOOP) end
    end
    print(string.format("PARK loop=%04X vector64=%08X pc=%06X sr=%04X", mem:read_u16(LOOP),
        mem:read_u32(0x100), cpu.state["PC"].value, cpu.state["SR"].value))
    return true
end)
add(function()                    -- wait until the CPU spins in the loop
    -- The idle firmware sleeps in STOP until a keyboard interrupt, so press a key.
    if frame % 120 == 0 then machine.natkeyboard:post("x") end
    local pc = cpu.state["PC"].value
    parked = (pc >= LOOP and pc <= LOOP + 4) and parked + 1 or 0
    if parked >= 10 then check("cpu-parked-in-ram", true, string.format("pc=%06X", pc)); return true end
    if frame > 1500 then
        check("cpu-parked-in-ram", false, string.format("pc=%06X sr=%04X", pc, cpu.state["SR"].value)); return nil
    end
    return false
end)

local array0
add(function()                    -- read identifier
    array0 = { rd(0), rd(1), rd(2), rd(3) }
    cmd(0, 0x90)
    local id = { rd(0), rd(1), rd(2), rd(3), rd(0x4000), rd(0x4001) }
    cmd(0, 0xff)
    local got = table.concat({ hex(id[1]), hex(id[2]), hex(id[3]), hex(id[4]) }, " ")
    check("read-id", got == "89 99 89 99", got)
    check("read-id-a0-only", id[5] == 0x89 and id[6] == 0x99, hex(id[5]) .. " " .. hex(id[6]))
    local back = { rd(0), rd(1), rd(2), rd(3) }
    check("read-array-after-id", back[1] == array0[1] and back[2] == array0[2]
        and back[3] == array0[3] and back[4] == array0[4])
    return true
end)

local function program(offset, value)
    cmd(offset, 0x40); cmd(offset, value)
    local status = rd(offset)
    cmd(offset, 0xff)
    return status
end

for _, b in ipairs(blocks) do
    local below, above = b.base - 1, b.base + b.size
    local points = { b.base, b.inside, b.base + b.size - 1 }
    add(function()                -- mark the block and its neighbours with 00
        for _, p in ipairs(points) do program(p, 0x00) end
        if below >= 0 then program(below, 0x00) end
        if above < 0x100000 then program(above, 0x00) end
        cmd(b.inside, 0x20); cmd(b.inside, 0xd0)
        wait_from = frame
        return true
    end)
    add(function()                -- poll the status register until ready
        local status = rd(b.inside)
        if status & 0x80 == 0 then
            if frame - wait_from > 300 then
                check("erase-" .. b.name, false, "status stays busy"); cmd(0, 0xff); return true
            end
            return false
        end
        local frames = frame - wait_from
        cmd(b.inside, 0xff)
        local erased = true
        for _, p in ipairs(points) do erased = erased and rd(p) == 0xff end
        local kept = (below < 0 or rd(below) == 0x00) and (above >= 0x100000 or rd(above) == 0x00)
        check("erase-" .. b.name, status == 0x80 and erased and kept,
            string.format("status=%s busy_frames=%d erased=%s neighbours_kept=%s",
                hex(status), frames, tostring(erased), tostring(kept)))
        return true
    end)
end

add(function()                    -- program into the erased last block; NOR only clears bits
    local a = 0xf0000
    local s1 = program(a, 0xa5); local v1 = rd(a)
    local s2 = program(a, 0xff); local v2 = rd(a)
    local s3 = program(a, 0x0f); local v3 = rd(a)
    check("program", s1 == 0x80 and v1 == 0xa5, "status=" .. hex(s1) .. " value=" .. hex(v1))
    check("program-ff-keeps", s2 == 0x80 and v2 == 0xa5, "value=" .. hex(v2))
    check("program-clears-bits-only", s3 == 0x80 and v3 == 0x05, "value=" .. hex(v3))
    check("neighbour-untouched", rd(a + 1) == 0xff and rd(a - 1) == 0xff)
    return true
end)

-- Same key flow as betawise tests/mame/asma3k/asma3k.lua: answer the backup
-- battery prompt, restart, select the mounted applet; it then idles in STOP.
local keys = { [60] = "y", [200] = "\r", [450] = "\r" }
emu.register_frame_done(function()
    frame = frame + 1
    if keys[frame] then machine.natkeyboard:post(keys[frame]) end
    if frame < 600 or step > #steps then return end
    local ok, res = pcall(steps[step])
    if not ok then
        check("lua", false, tostring(res)); step = #steps + 1
    elseif res == nil then
        step = #steps + 1
    elseif res then
        step = step + 1
    end
    if step > #steps then
        print(string.format("SUMMARY %d/%d", #results - failures, #results))
        print((failures == 0 and #results > 0) and "PASS flash-device" or "FAIL flash-device")
        machine:exit()
    end
end)
