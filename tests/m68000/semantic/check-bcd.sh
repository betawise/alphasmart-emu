#!/bin/bash
# Run a single assembled image on a local QEMU Linux-user build and Moira.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
qemu=$(realpath "${1:?pass the patched qemu-m68k executable}")
library=$(realpath "${2:?pass the Moira build directory}")
test -x "$qemu"
test -f "$library/libmoira.a"
scratch=$(mktemp -d "$PWD/.research-work/bcd-sweep.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT TERM HUP
export TMPDIR="$scratch"
ulimit -c 0
cd "$scratch"

m68k-linux-gnu-as -m68000 "$here/debug-dispatch.S" -o dispatch.o
m68k-linux-gnu-objcopy -O binary -j .text dispatch.o dispatch.bin
test "$(wc -c < dispatch.bin)" -eq 128
m68k-linux-gnu-as -m68000 "$here/bcd-sweep.S" -o sweep.o
# The RWX warning is expected for the self-modifying guest dispatcher.
m68k-linux-gnu-ld -T "$here/bcd.ld" -o sweep sweep.o
m68k-linux-gnu-objcopy -O binary -j .text sweep sweep.bin
c++ -O2 -std=c++20 -DNDEBUG -DMOIRA_EMULATE_ADDRESS_ERROR=true \
    -DMOIRA_ENABLE_DASM=false -I"$library/Moira" "$here/bcd-moira.cpp" \
    "$library/libmoira.a" -o bcd-moira

# Relocate guest address zero above the host's low-address guard.
timeout 60 "$qemu" -cpu m68000 -B 0x40000000 ./sweep > qemu.bin
timeout 120 ./bcd-moira < sweep.bin > moira.bin
python3 -B "$here/check_bcd.py" qemu.bin moira.bin
