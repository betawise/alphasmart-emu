#!/bin/bash
# Run from the workspace root. Source archives may be supplied offline.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
library=$(realpath "${1:?pass a directory containing libmoira.a and Moira/}")
shift
test -f "$library/libmoira.a"
test -f "$library/Moira/Moira.h"
scratch=$(mktemp -d "$PWD/.research-work/cores.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT TERM HUP
export TMPDIR="$scratch"
ulimit -c 0

source "$here/sources.sh"
python3 -B "$here/instrument.py" "$scratch"
bash "$here/build-probes.sh" "$scratch" "$library"
(
    cd "$scratch/qemu"
    ./configure --target-list=m68k-softmmu --without-default-devices \
        --without-default-features --enable-tcg --python="${QEMU_PYTHON:-$(command -v python3)}" \
        --disable-werror --disable-docs --disable-download --disable-tools \
        --disable-plugins --disable-debug-info --disable-pie --extra-cflags=-O0 \
        --extra-ldflags=-no-pie
    cd build
    make -j1 JOBS=1 qemu-system-m68k
    timeout 45 ./qemu-system-m68k -M none -cpu m68000 -m 4M -display none \
        -nodefaults -no-user-config -accel tcg,thread=single > "$scratch/qemu.out"
)
python3 -B "$here/cores.py" "$scratch"/*.out "$@"
