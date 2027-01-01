#!/bin/bash
# The pinned archive includes its own binary reader. No emulator is linked.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d "$PWD/.research-work/semantic.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT TERM HUP
export TMPDIR="$scratch"
source "$here/../corpus.sh"
prepare_corpus "$scratch"
PYTHONPATH="$here/..:$scratch" python3 -B "$here/audit.py" "$scratch/v1" "$@"
