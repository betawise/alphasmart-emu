#!/bin/bash
# Run the Moira first-word audit from the workspace root.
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

c++ -std=c++20 -DNDEBUG -DMOIRA_EMULATE_ADDRESS_ERROR=true \
    -DMOIRA_ENABLE_DASM=false -I"$library/Moira" "$here/moira.cpp" \
    "$library/libmoira.a" -o "$scratch/moira-probe"
timeout 60 "$scratch/moira-probe" > "$scratch/moira.out"
python3 -B "$here/cores.py" "$scratch/moira.out" "$@"
