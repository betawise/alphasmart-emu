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

source "$here/../sources.sh"
source "$here/../corpus.sh"
prepare_corpus "$scratch/sst"
export PYTHONPATH="$here/..:$scratch/sst"
export SST_INPUT="$scratch/cases.bin"
export SST_OUTPUT="$scratch/qemu.out"
comparison=${1:-}
if [[ $comparison == --semantic || $comparison == --both ]]; then
    shift
    export SEMANTIC_AUDIT=1
    export SST_CHANGES="$scratch/qemu.delta"
fi
(
    cd "$scratch"
    python3 -B "$here/prepare.py" sst/v1
    python3 -B "$here/adapters.py"
)
bash "$here/build.sh" "$scratch" "$library"
(
    cd "$scratch/qemu"
    ./configure --target-list=m68k-softmmu --without-default-devices \
        --without-default-features --enable-tcg --python="${QEMU_PYTHON:-$(command -v python3)}" \
        --disable-werror --disable-docs --disable-download --disable-tools \
        --disable-plugins --disable-debug-info --disable-pie --extra-cflags=-O0 \
        --extra-ldflags=-no-pie
    cd build
    make -j1 JOBS=1 qemu-system-m68k
    timeout 240 ./qemu-system-m68k -M none -cpu m68000 -m 16M -display none \
        -nodefaults -no-user-config -accel tcg,thread=single,tb-size=512
)
if [[ $comparison == --both ]]; then
    python3 -B "$here/compare_results.py" "$scratch" "$@"
fi
if [[ ${SEMANTIC_AUDIT:-0} == 1 ]]; then
    python3 -B "$here/../semantic/compare_cores.py" "$scratch" "$@"
else
    python3 -B "$here/compare_results.py" "$scratch" "$@"
fi
