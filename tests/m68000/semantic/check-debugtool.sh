#!/bin/bash
# Exercise the assembled routine via the real DebugTool call dialog on AS3000.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$PWD
tests=$root/betawise/tests
applet=$root/betawise/applets/DebugTool/build/DebugTool
scratch=$(mktemp -d "$root/.research-work/debug-ir.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT TERM HUP
export TMPDIR="$scratch"
cd "$scratch"
m68k-linux-gnu-as -m68000 "$here/debugtool.S" -o probe.o
m68k-linux-gnu-objcopy -O binary -j .text probe.o probe.bin
test "$(stat -c %s probe.bin)" = 64
xxd -g2 -c8 probe.bin
m68k-linux-gnu-as -m68000 "$here/debug-faults.S" -o faults.o
m68k-linux-gnu-objcopy -O binary -j .text faults.o faults.bin
test "$(stat -c %s faults.bin)" = 84
xxd -g2 -c8 faults.bin
printf '%s\n' 'word - 00004E71 -' 'long - 00002100 -' 'marker - 00007055 -' > tests
cat "$here/fault-cases.txt" >> tests
m68k-linux-gnu-as -m68000 -I "$here" "$here/debug-batch.S" -o batch.o
m68k-linux-gnu-objcopy -O binary -j .text batch.o batch.bin
test "$(stat -c %s batch.bin)" = 222
echo 'batch - 0000000E -' >> tests
m68k-linux-gnu-as -m68000 "$here/debug-dispatch.S" -o dispatch.o
m68k-linux-gnu-objcopy -O binary -j .text dispatch.o dispatch.bin
test "$(stat -c %s dispatch.bin)" = 128
echo 'dispatch - 7080CA41 -' >> tests
m68k-linux-gnu-as -m68000 --defsym full_bcd=1 "$here/debug-dispatch.S" -o decimal.o
m68k-linux-gnu-objcopy -O binary -j .text decimal.o decimal.bin
test "$(stat -c %s decimal.bin)" = 128
echo 'decimal - A0D31C87 -' >> tests
m68k-linux-gnu-as -m68000 -I "$here" "$here/debug-sum.S" -o sum.o
m68k-linux-gnu-objcopy -O binary -j .text sum.o sum.bin
echo 'sum - E32D0C76 -' >> tests
m68k-linux-gnu-as -m68000 "$here/debug-calls.S" -o calls.o
m68k-linux-gnu-objcopy -O binary -j .text calls.o calls.bin
test "$(stat -c %s calls.bin)" = 114
echo 'calls - 000E0012 -' >> tests
while read -r mode patch expected moira; do
    if [[ $# -gt 0 && " $* " != *" $mode "* ]]; then
        continue
    fi
    mkdir "$mode"
    (
        cd "$mode"
        cp ../probe.bin code.bin
        case "$mode" in
            sum|dispatch|decimal|calls) cp "../$mode.bin" code.bin ;;
            batch) cp ../batch.bin code.bin ;;
            word) : ;;
            long)
                printf '\x21' | dd of=code.bin bs=1 seek=42 conv=notrunc status=none
                ;;
            marker)
                printf '\x70\x55' | dd of=code.bin bs=1 seek=44 conv=notrunc status=none
                ;;
            *)
                cp ../faults.bin code.bin
                printf '%s' "$patch" | xxd -r -p |
                    dd of=code.bin bs=1 seek=42 conv=notrunc status=none
                ;;
        esac
        {
            echo "local results = {$(awk '{print "0x" substr($3,3,2) substr($3,7,2) ","}' "$here/fault-cases.txt")}"
            echo "local test_case = 'debug-$mode'"
            echo "local expected = 'Return value = 0x$expected'"
            echo 'local symbols = {'
            m68k-linux-gnu-nm -P "$applet.elf" |
                awk '$1 ~ /^(g_scratch|g_pAddress|g_cursor)$/ {
                    printf "    %s = 0x%s,\n", $1, $3
                }'
            echo '}'
            cat "$tests/mame/asma3k/asma3k.lua"
            sed '/^if test_case == "memory" then/,$d' "$tests/debugtool/asma3k/DebugTool.lua"
            echo "local code = {$(od -An -v -tu1 code.bin | xargs | tr ' ' ',')}"
            cat <<'LUA'
local previous
at(533, function()
    previous = memory:read_u32(12)
    assert(scratch % 2 == 0)
end)
at(535, function()
    if test_case == "debug-batch" then
        for offset = 0, 255 do memory:write_u8(scratch + offset, 0xa5) end
    end
    for index, byte in ipairs(code) do
        memory:write_u8(scratch + index - 1, byte)
    end
end)
chord(550, ctrl, key_i)
text(680, "\r")
tap(750, backspace)
local wrapper = test_case == "debug-batch" or test_case == "debug-sum"
text(800, wrapper and "0x54" or "0x0")
chord(970, shift, equals)
text(1030, "\r")
text(1160, "c")
text(1330, "\r")
local decimal = test_case == "debug-decimal"
local sweep = test_case == "debug-dispatch" or decimal
at(decimal and 3400 or sweep and 2900 or 1450, function()
    if sweep then
        local signatures = {
            0x0F005712, 0xB009E1FE, 0x41C7DE4B, 0xFC124E6C,
            0x306783E9, 0x69901326, 0xFA274C97, 0xC80D8397
        }
        if decimal then
            signatures = {
                0x0F005712, 0xB009E1FE, 0x41C7DE4B, 0xFC124E6C,
                0x574865B1, 0x10DCD507, 0x0B1EB752, 0x1A81300F,
                0xF9D61265, 0x308029D1
            }
        end
        for index, signature in ipairs(signatures) do
            assert(memory:read_u32(scratch + 128 + (index - 1) * 4) == signature)
        end
    end
    assert(memory:read_u32(12) == previous, "address-error vector changed")
    expect_text(expected)
    if test_case == "debug-batch" then
        for index, word in ipairs(results) do
            local address = scratch + 0xe0 + (index - 1) * 2
            local value = memory:read_u16(address)
            assert(value == word, string.format("test %d read %04X", index, value))
        end
        assert(memory:read_u16(scratch + 0xde) == 0xa5a5)
        assert(memory:read_u32(scratch + 0xfc) == 0xa5a5a5a5)
    else
        print("PASS " .. test_case .. " " .. expected)
    end
end)
if test_case == "debug-batch" then
    text(1500, " ")
    for section = 0, 1 do
        local frame = 1650 + section * 400
        local offset = 0xe0 + section * 16
        scratch_jump(frame, string.format("%x", offset))
        at(frame + 310, function()
            expect_address(scratch + offset)
            local hex = ""
            for line in lcd():gmatch("[^\n]+") do
                hex = hex .. line:sub(9, 32):gsub(" ", "")
            end
            local first = (scratch + offset) % 8 * 2 + 1
            local wanted = ""
            for i = section * 8 + 1, math.min(14, section * 8 + 8) do
                wanted = wanted .. string.format("%04X", results[i])
            end
            assert(hex:sub(first, first + #wanted - 1) == wanted, lcd())
            print("Readback " .. wanted)
            if section == 1 then print("PASS " .. test_case .. " " .. expected) end
        end)
    end
end
run()
LUA
        } > check.lua
        seconds=30
        if [[ $mode == batch || $mode == dispatch ]]; then seconds=60; fi
        if [[ $mode == decimal ]]; then seconds=75; fi
        SDL_VIDEODRIVER=dummy timeout 120 "$root/mame/mame" asma3k -noreadconfig \
            -rompath "$root/mame/roms" -nvram_directory nvram -snapshot_directory snap \
            -applet "$applet.OS3KApp" -video none -sound none -nothrottle \
            -frameskip 0 -noautoframeskip -seconds_to_run "$seconds" -autoboot_delay 0 \
            -autoboot_script "$PWD/check.lua" >mame.log 2>&1
        grep "^PASS debug-$mode " mame.log || { tail -20 mame.log; exit 1; }
    )
done < tests
