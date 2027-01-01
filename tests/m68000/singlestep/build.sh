#!/bin/bash
# Build in an already instrumented disposable source directory.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(realpath "$1")
library=$(realpath "$2")
cd "$scratch"
export TMPDIR="$scratch"
ulimit -c 0
export SST_INPUT=$scratch/cases.bin

run_probe() {
    local name=$1
    shift
    if [[ ${SEMANTIC_AUDIT:-0} == 1 ]]; then
        export SST_CHANGES="$scratch/$name.delta"
    fi
    SST_OUTPUT="$scratch/$name.out" "$@"
}

c++ -std=c++20 -DNDEBUG -DMOIRA_EMULATE_ADDRESS_ERROR=true \
    -DMOIRA_ENABLE_DASM=false -I"$library/Moira" "$here/moira.cpp" \
    "$library/libmoira.a" -o moira-probe
run_probe moira timeout 120 ./moira-probe

cc mus/m68kmake.c -o generate-musashi
./generate-musashi mus mus/m68k_in.c
cc -Imus -DM68K_EMULATE_PREFETCH=1 -DM68K_EMULATE_ADDRESS_ERROR=1 \
    -DM68K_EMULATE_TRACE=0 -DM68K_INSTRUCTION_HOOK=1 \
    "$here/musashi.c" mus/m68kcpu.c mus/m68kops.c mus/softfloat/softfloat.c \
    -lm -o musashi-probe
run_probe musashi timeout 120 ./musashi-probe

cmake -S uc -B uc-build -DUNICORN_ARCH=m68k -DUNICORN_BUILD_TESTS=OFF \
    -DCMAKE_BUILD_TYPE=Debug -DBUILD_SHARED_LIBS=ON
make -C uc-build -j1 JOBS=1 unicorn
cc -Iuc/include "$here/unicorn.c" -Luc-build -Wl,-rpath,"$scratch/uc-build" \
    -lunicorn -o unicorn-probe
# Keep a host libunicorn with the same SONAME out of the probe.
export LD_LIBRARY_PATH="$scratch/uc-build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
ldd ./unicorn-probe | grep -F "$scratch/uc-build/libunicorn"
run_probe slot-zero timeout 300 ./unicorn-probe slot-zero
python3 -B "$here/run_unicorn.py"
