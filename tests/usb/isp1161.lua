-- SPDX-FileCopyrightText: 2026 Alpaxo Systems
-- SPDX-License-Identifier: BSD-3-Clause
-- Drive the original 2005 SmallROM service keys. No guest memory writes.
local exports = { name = "isp1161" }
local done_path = assert(os.getenv("ISP1161_DONE"))

function exports.startplugin()
    local taps, frame_subscription = {}, nil
    emu.register_prestart(function()
        local machine = manager.machine
        local cpu = machine.devices[":maincpu"]
        local mem = cpu.spaces.program
        local function key(name, down)
            for _, port in pairs(machine.ioport.ports) do
                for _, field in pairs(port.fields) do
                    if field.name == name or field.name:sub(1, #name + 2) == name .. " [" then
                        if down then field:set_value(1) else field:clear_value() end
                        return
                    end
                end
            end
            error("Missing Neo key " .. name)
        end

        local chord = { "Right Shift", "Comma", "Period", "Slash" }
        for _, name in ipairs(chord) do key(name, true) end
        local letters = { "E", "R", "N", "I", "E" }
        local ready, release, held = -1, -1, nil
        -- Inside the scan routine after MOVEM, saved D7 is the letter index.
        taps.scan = mem:install_read_tap(0x400740, 0x400741, "scan", function()
            local sp = cpu.state.SP.value
            local ret = mem:read_u32(sp + 8)
            if ret == 0x4012e2 then release = mem:read_u32(sp + 4) end
            if ret == 0x4012e8 then ready = mem:read_u32(sp + 4) end
        end)
        local updater = false
        local device_command
        local configured = 0
        taps.endpoints = mem:install_write_tap(0x02000004, 0x02000007, "endpoints", function(address, value)
            if address == 0x02000006 then
                device_command = value & 0xff
            elseif device_command and device_command >= 0x20 and device_command <= 0x2f
                and value & 0x80 ~= 0 then
                assert(value & 0x30 == 0 and value & 15 <= 3,
                    "updater needs double-buffered, isochronous or oversized endpoints")
                configured = configured + 1
            end
        end)
        taps.uart = mem:install_write_tap(0xfffff900, 0xfffff901, "updater", function()
            local pc = cpu.state.PC.value
            if pc >= 0x4015b6 and pc < 0x4015d0 then updater = true end
        end)
        local function on_frame()
            if release >= 0 then
                for _, name in ipairs(chord) do key(name, false) end
                if held and (release > held or updater) then
                    key(letters[held + 1], false)
                    held = nil
                end
                if not updater and not held and ready >= release and ready < #letters then
                    held = ready
                    key(letters[held + 1], true)
                end
            end
            -- The host creates this marker only after the complete updater
            -- exchange, so exit does not depend on a UART register trace.
            local done = io.open(done_path, "r")
            if done then
                done:close()
                assert(configured > 0, "updater endpoint configuration not observed")
                machine:exit()
            end
        end
        frame_subscription = emu.add_machine_frame_notifier(on_frame)
    end)
end
return exports
