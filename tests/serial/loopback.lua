-- SPDX-License-Identifier: GPL-3.0-or-later
-- Exercise both UARTs and drain the RX FIFO with real CPU bus accesses.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local frame = 0
local payload = {0x00, 0x96, 0xff}
local function write(base, offset, value) mem:write_u16(base + offset, value) end
local function read(base, offset) return mem:read_u16(base + offset) end

local function step()
    frame = frame + 1
    if frame == 1 then
        -- Keep the CPU running without allowing stock startup to reprogram
        -- the UARTs or service their interrupts during the fixture.
        mem:write_u16(0x30000, 0x60fe)
        local drain = {0x31f9,0xffff,0xf904,0x3100, 0x31f9,0xffff,0xf914,0x3102, 0x60fe}
        for index, word in ipairs(drain) do mem:write_u16(0x30010 + (index-1)*2, word) end
        cpu.state.SR.value = 0x2700
        cpu.state.PC.value = 0x30000
        for channel = 0, 1 do write(0xfffff900 + channel*16, 0, 0) end
        return
    end
    local phase = frame - 1
    if phase == 1 then
        for channel = 0, 1 do
            local base = 0xfffff900 + channel * 16
            write(base, 0, 0)
            write(base, 6, 0x0800) -- Bypass CTS on the unmounted channel.
            write(base, 2, 0x010b)
            write(base, 8, channel == 0 and 0x1000 or 0x1020)
            write(base, 0, 0xe108)
        end
    elseif phase % 2 == 0 then
        assert(mem:read_u16(0xfffff312) & 0x1004 == 0x1004, "missing UART interrupt")
        for channel = 0, 1 do
            local base = 0xfffff900 + channel * 16
            assert(mem:read_u8(base + 4) & 0x20 ~= 0, "missing RX-ready status")
        end
        cpu.state.PC.value = 0x30010
        return
    else
        local byte = payload[(phase - 1)//2]
        for channel = 0, 1 do
            local value = mem:read_u16(0x3100 + channel*2)
            assert(value & 0x2fff == (0x2000 | byte),
                ("UART %d expected %02x, received %04x"):format(channel + 1, byte, value))
        end
        local pending = mem:read_u16(0xfffff312) & 0x1004
        assert(pending == 0, ("RX interrupt did not clear: %04x"):format(pending))
    end
    local byte = payload[(phase + 1)//2]
    if not byte then
        print("PASS UART1 NRZ and UART2 SIR loopback")
        machine:exit()
        return
    end
    for channel = 0, 1 do
        local base = 0xfffff900 + channel * 16
        mem:write_u8(base + 7, byte)
        assert(read(base, 4) & 0x2000 == 0, "received a frame before bit time elapsed")
    end
end

emu.register_frame_done(function()
    local ok, message = pcall(step)
    if not ok then
        print(message)
        machine:exit()
    end
end)
