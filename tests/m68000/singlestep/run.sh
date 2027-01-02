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

source "$here/../corpus.sh"
prepare_corpus "$scratch/sst"
export PYTHONPATH="$here/..:$scratch/sst"
export SST_INPUT="$scratch/cases.bin"
export SST_OUTPUT="$scratch/moira.out"
comparison=${1:-}
if [[ $comparison == --semantic || $comparison == --both ]]; then
    shift
    export SEMANTIC_AUDIT=1
    export SST_CHANGES="$scratch/moira.delta"
fi
(
    cd "$scratch"
    python3 -B "$here/prepare.py" sst/v1
)
c++ -std=c++20 -DNDEBUG -DMOIRA_EMULATE_ADDRESS_ERROR=true \
    -DMOIRA_ENABLE_DASM=false -I"$library/Moira" "$here/moira.cpp" \
    "$library/libmoira.a" -o "$scratch/moira-probe"
timeout 120 "$scratch/moira-probe"
if [[ $comparison == --both ]]; then
    python3 -B "$here/compare_results.py" "$scratch" "$@"
fi
if [[ ${SEMANTIC_AUDIT:-0} == 1 ]]; then
    python3 -B "$here/../semantic/compare_cores.py" "$scratch" "$@"
else
    python3 -B "$here/compare_results.py" "$scratch" "$@"
fi
