#!/bin/bash
# Firmware-free Moira check of the complete scratch routine, including recovery.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
library=$(realpath "${1:?pass the Moira build directory}")
scratch=$(mktemp -d "$PWD/.research-work/moira-faults.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT TERM HUP
export TMPDIR="$scratch"
ulimit -c 0
cd "$scratch"
m68k-linux-gnu-as -m68000 "$here/debug-faults.S" -o probe.o
m68k-linux-gnu-objcopy -O binary -j .text probe.o probe.bin
c++ -std=c++20 -DNDEBUG -DMOIRA_EMULATE_ADDRESS_ERROR=true \
    -DMOIRA_ENABLE_DASM=false -I"$library/Moira" "$here/check-faults.cpp" \
    "$library/libmoira.a" -o check
expected=()
while read -r mode patch sst moira; do
    expected+=("${moira:2:2}${moira:6:2}")
    cp probe.bin code.bin
    printf '%s' "$patch" | xxd -r -p |
        dd of=code.bin bs=1 seek=42 conv=notrunc status=none
    printf '%-12s ' "$mode"
    ./check "$moira" < code.bin
done < "$here/fault-cases.txt"
m68k-linux-gnu-as -m68000 -I "$here" "$here/debug-batch.S" -o batch.o
m68k-linux-gnu-objcopy -O binary -j .text batch.o batch.bin
cmp -n 84 probe.bin batch.bin
awk '{print $2}' "$here/fault-cases.txt" | xxd -r -p > cases.bin
tail -c +139 batch.bin | cmp cases.bin -
printf '%-12s ' batch
./check 0000000e "${expected[@]}" < batch.bin
for mode in sum dispatch; do
    m68k-linux-gnu-as -m68000 -I "$here" "$here/debug-$mode.S" -o "$mode.o"
    m68k-linux-gnu-objcopy -O binary -j .text "$mode.o" "$mode.bin"
done
printf '%-12s ' sum
./check 52A8A531 sum < sum.bin
printf '%-12s ' dispatch
./check 7080CA41 0F005712 B009E1FE 41C7DE4B FC124E6C \
    306783E9 69901326 FA274C97 C80D8397 < dispatch.bin
m68k-linux-gnu-as -m68000 --defsym full_bcd=1 "$here/debug-dispatch.S" -o decimal.o
m68k-linux-gnu-objcopy -O binary -j .text decimal.o decimal.bin
python3 -B "$here/check_dispatch.py" dispatch.bin decimal.bin
# A previous original run leaves SBCD in the slot.
printf '\x83\x00' | dd of=decimal.bin bs=1 seek=40 conv=notrunc status=none
printf '%-12s ' decimal
./check A0D31C87 0F005712 B009E1FE 41C7DE4B FC124E6C \
    574865B1 10DCD507 0B1EB752 1A81300F F9D61265 308029D1 < decimal.bin
m68k-linux-gnu-as -m68000 "$here/debug-calls.S" -o calls.o
m68k-linux-gnu-objcopy -O binary -j .text calls.o calls.bin
printf '%-12s ' calls
./check 000E0012 calls < calls.bin
