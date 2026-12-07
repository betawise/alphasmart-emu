-- SPDX-FileCopyrightText: 2026 Alpaxo Systems
-- SPDX-License-Identifier: BSD-3-Clause
-- Execute the user's original Control Panel 1.7 LCD RAM diagnostic in scratch RAM.
-- No vendor instructions are included here. The Python runner checks image identity.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local output = assert(os.getenv("CP_DIAG_OUTPUT"))
local image = assert(io.open(assert(os.getenv("CP_DIAG_IMAGE")), "rb"))
assert(image:seek("set", 0x3b2e))
local routine = assert(image:read(0x3c3a - 0x3b2e))
image:close()
assert(#routine == 268, "incomplete diagnostic")
local code, stop, stack = 0x60000, 0x70000, 0x78000
local ports = {0x1008000, 0x1000000}
local ram = {}
for n = 1, 2 do
    ram[n] = emu.item(assert(machine.devices[":lcd" .. (n - 1)].items["0/m_ddram"]))
    assert(ram[n].size == 1 and ram[n].count == 1188, "unsupported controller geometry")
end
local trace = assert(io.open(output .. "/bus.tsv", "w"))
trace:write("case\tcontroller\toperation\tvalue\tmask\n")
local results = assert(io.open(output .. "/assertions.tsv", "w"))
results:write("case\tassertion\tpassed\n")
local scenarios = {"clean", "fault-left", "fault-right", "clean-after-fault"}
local index, phase, deadline, samples, finished = 0, "start", 0, 0, false
local counts, injections, snapshot, taps = {}, 0, nil, {}
local function check(value, message)
    results:write((scenarios[index] or "setup") .. "\t" .. message .. "\t" .. tostring(not not value) .. "\n")
    results:flush()
    assert(value, message)
end
local function command(n, value) mem:write_u8(ports[n], value) end
local function capture(suffix)
    local blocks = {}
    for n = 1, 2 do
        blocks[n] = ram[n]:read_block(0, 1188)
        local f = assert(io.open(output .. "/" .. scenarios[index] .. "-" .. suffix .. "-lcd" .. n .. ".ram", "wb"))
        f:write(blocks[n]); f:close()
    end
    return table.concat(blocks)
end
local function remove_taps()
    for _, tap in ipairs(taps) do tap:remove() end
    taps = {}
end
local function start(frame)
    index = index + 1
    if not scenarios[index] then
        finished = true
        trace:close(); results:close()
        print("PASS Control Panel LCD RAM: original routine, full RAM, bus counts, independent controller faults")
        machine:exit()
        return
    end
    cpu.state.SR.value = 0x2700
    mem:write_u16(stop, 0x60fe)
    cpu.state.SP.value = stack
    cpu.state.PC.value = stop
    -- Establish defined device state and a nonzero untouched icon-page sentinel.
    for n = 1, 2 do
        command(n, 0xe2); command(n, 0xe2); command(n, 0xee)
        command(n, 0xb8); command(n, 0x10); command(n, 0)
        for col = 0, 131 do mem:write_u8(ports[n] + 1, (col + n) % 2) end
    end
    for i = 1, #routine do mem:write_u8(code + i - 1, routine:byte(i)) end
    mem:write_u32(stack, stop)
    mem:write_u32(stack + 4, 0x13579bdf)
    mem:write_u32(stack - 24, 0x2468ace0) -- routine saves exactly five registers
    counts, injections, samples, snapshot = {}, 0, 0, nil
    for n = 1, 2 do
        local controller = n
        counts[n] = {read=0, write=0, command=0}
        taps[#taps + 1] = mem:install_read_tap(ports[n], ports[n] + 1,
            "cp-read-" .. n, function(_, data, mask)
                if mask & 0xff ~= 0 then
                    counts[controller].read = counts[controller].read + 1
                    local inject = (index == 2 and controller == 1) or (index == 3 and controller == 2)
                    -- First read is dummy; corrupt only the first compared byte.
                    if inject and counts[controller].read == 2 then
                        data = data ~ 1
                        injections = injections + 1
                    end
                    trace:write(string.format("%s\t%d\tread\t%04x\t%04x\n", scenarios[index], controller, data, mask))
                end
                return data
            end)
        taps[#taps + 1] = mem:install_write_tap(ports[n], ports[n] + 1,
            "cp-write-" .. n, function(_, data, mask)
                local operation = mask & 0xff ~= 0 and "write" or "command"
                counts[controller][operation] = counts[controller][operation] + 1
                trace:write(string.format("%s\t%d\t%s\t%04x\t%04x\n", scenarios[index], controller, operation, data, mask))
            end)
    end
    cpu.state.PC.value = code
    phase, deadline = "running", frame + 120
end
local frame = 0
emu.register_frame_done(function()
    if finished then return end
    frame = frame + 1
    local ok, err = pcall(function()
        if phase == "start" then start(frame); return end
        if phase == "running" then
            local pc = cpu.state.PC.value
            if pc ~= stop and pc ~= stop + 2 then
                if frame >= deadline then check(false, string.format("native return deadline PC=%x", pc)) end
                return
            end
            remove_taps()
            trace:flush()
            check(cpu.state.D0.value == ((index == 2 or index == 3) and 3 or 2), "native diagnostic status")
            check(cpu.state.SP.value == stack + 4, "balanced return stack")
            check(mem:read_u32(stack + 4) == 0x13579bdf and mem:read_u32(stack - 24) == 0x2468ace0, "stack sentinels")
            check(injections == ((index == 2 or index == 3) and 1 or 0), "fault injection count")
            for n = 1, 2 do
                check(counts[n].read == 8 * 133, "controller " .. n .. " reads including dummy")
                check(counts[n].write == 8 * 132, "controller " .. n .. " writes")
                check(counts[n].command == 48, "controller " .. n .. " addressing commands")
            end
            phase = "capture"
        end
        if phase == "capture" then
            samples = samples + 1
            local raw = capture(tostring(samples))
            local expected = {}
            for n = 1, 2 do
                for i = 0, 1055 do expected[#expected + 1] = string.char(((n - 1) * 1056 + i) % 256) end
                for col = 0, 131 do expected[#expected + 1] = string.char((col + n) % 2) end
            end
            check(raw == table.concat(expected), "full controller RAM and preserved icon pages sample " .. samples)
            check(not snapshot or snapshot == raw, "stable RAM sample " .. samples)
            snapshot = raw
            if samples == 3 then phase = "start" end
        end
    end)
    if not ok then
        finished = true
        remove_taps()
        pcall(function() capture("failure") end)
        trace:close(); results:close()
        print("FAIL Control Panel LCD RAM: " .. tostring(err))
        machine:exit()
    end
end)
