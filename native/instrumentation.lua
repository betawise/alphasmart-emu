-- SPDX-License-Identifier: GPL-3.0-or-later
-- Firmware-free contract for the two Lua bindings.
local path = os.tmpname()
local temporary = os.getenv("TMPDIR")
if temporary and temporary ~= "" then
    os.remove(path)
    path = temporary .. "/" .. path:match("[^/]+$")
end
for _, profile in ipairs({
    {"Neo", 0x200000}, {"Neo2", 0x400000}, {"3000", 0x100000}, {false, 0x400000},
}) do
    local file = assert(io.open(path, "wb"))
    file:write(string.pack(">I4I4", 0x30000, 0x1000), string.rep("\255", profile[2] - 8))
    file:close()
    local ok, err = pcall(board.load, profile[1], path)
    os.remove(path)
    assert(ok, err)
    assert(#board.storage(false) == profile[2], "model flash geometry")
end

local function program(...)
    for i, word in ipairs({...}) do board.memory(0x1000 + (i - 1) * 2, 16, word) end
    board.register("PC", 0x1000)
end

-- Run the same push/pop twice without rewriting or invalidating its code.
-- The second run must observe a store translated before the first probe.
program(0x2f00, 0x221f, 0x60fe)
board.run(20)
board.register("PC", 0x1000)
board.stack(0x2f000, 0x2ffff)
board.run(40)
assert(board.stack() == 0x2fffc, "late stack hook on cached code")

-- MOVEQ #7,D0 / MOVE.L D0,-(SP) / MOVE.L (SP)+,D1 / BRA.S *
program(0x7007, 0x2f00, 0x221f, 0x60fe)
board.run(100, 0x1002, 0x1006)
assert(board.register("CURPC") == 0x1002 and board.register("D0") == 7, "PC boundary")
local writes, calls = {}, 0
board.tap(true, 0x2fffc, 0x2ffff, function(address, data, mask)
    assert(mask == 0xffff, "word mask")
    calls = calls + 1
    writes[address] = data
end)
board.stack(0x2f000, 0x2ffff)
board.run(110)
assert(board.stack() == 0x2fffc, "low water mark")
assert(calls == 2, "overlapping stack and memory probes")
assert(writes[0x2fffc] == 0 and writes[0x2fffe] == 7, "long write")
assert(board.register("D1") == 7 and board.register("SP") == 0x30000, "stack restore")

-- Replace translated RAM code at the same address.
program(0x70ff, 0x60fe)
board.run(130)
assert(board.register("D0") == 0xffffffff and board.register("SR") & 15 == 8, "code update")
board.register("D0", 0x12345678)
board.register("SR", 0x2015)
assert(board.register("SR") == 0x2015 and board.register("D0") == 0x12345678, "SR sample")

-- A guest routine overwrites a subroutine it has already called, as
-- the firmware does when reusing stack space for flash routines.
-- BSR / MOVE.W #$7002,$1010.W / BSR / BRA.S * / padding / MOVEQ / RTS
program(0x610e, 0x31fc, 0x7002, 0x1010, 0x6106, 0x60fe, 0x4e71, 0x4e71, 0x7001, 0x4e75)
board.run(160)
assert(board.register("D0") == 2, "guest replacement of translated RAM code")
if board.on_execute then
    -- MOVE.W $1004.W,D0 reads the opcode as data before it executes.
    local calls = 0
    board.on_execute(0x1004, function()
        assert(board.register("CURPC") == 0x1004)
        assert(board.register("D0") & 0xffff == 0x7209)
        calls = calls + 1
    end)
    program(0x3038, 0x1004, 0x7209, 0x60fe)
    board.run(180)
    assert(calls == 1 and board.register("D1") == 9, "execution-only callback")
end
-- Pause at the first store and observe committed RAM before the next
-- block runs. Continue to the same deadline without changing PC.
assert(not pcall(board.pause))
program(0x31fc, 0x1234, 0x2000, 0x6002, 0x4e71, 0x31fc, 0x5678, 0x2000, 0x60fe)
local captured = false
board.tap(true, 0x2000, 0x2001, function()
    if not captured then
        captured = true
        board.pause()
    end
end)
local deadline = board.run() + 100
assert(board.run(deadline) < deadline and captured)
assert(string.unpack(">I2", board.storage(true), 0x2001) == 0x1234)
assert(board.run(deadline) >= deadline and board.memory(0x2000, 16) == 0x5678)
print("Lua instrumentation passed")
