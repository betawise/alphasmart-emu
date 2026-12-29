#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Destructive test for a disposable Linux client with an imported wx guest.
set -eu
case "${1:-}" in
    --replace-disposable-file-1) [ "$#" = 1 ] || exit 2 ;;
    --install-disposable-calculator|--check-calculator)
        [ "$#" = 2 ] && [ -f "$2" ] || exit 2 ;;
    *) echo "Usage: $0 --replace-disposable-file-1 | --install-disposable-calculator PACKAGE | --check-calculator PACKAGE" >&2
       exit 2 ;;
esac

check_device() {
    count=0
    for device in /sys/bus/usb/devices/*; do
        [ -f "$device/idVendor" ] || continue
        read -r vendor < "$device/idVendor"
        [ "$vendor" = 081e ] || continue
        case "$(readlink -f "$device")" in
            */vhci_hcd.*/*) ;;
            *) echo "Refusing physical USB device" >&2; exit 1 ;;
        esac
        count=$((count+1))
        product=$(cat "$device/idProduct")
    done
    [ "$count" = 1 ] && [ "$product" = "$1" ] || {
        echo "Expected one imported 081e:$1" >&2
        exit 1
    }
}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
check_device bd04
neotools mode --comms
check_device bd01
if [ "$1" != --replace-disposable-file-1 ]; then
    neotools applets inspect "$2" >"$work/package"
    neotools applets list >"$work/applets"
    python3 - "$1" "$work/package" "$work/applets" <<'PYTHON'
import json
from pathlib import Path
import sys

mode, package_path, list_path = sys.argv[1:]
package = json.loads(Path(package_path).read_text())['header']
applets = json.loads(Path(list_path).read_text())
if package['applet_id'] != 0xa002 or package['name'] != 'Calculator':
    raise SystemExit('Expected the model-specific Calculator package')
installed = [item for item in applets if item['applet_id'] == 0xa002]
if mode == '--install-disposable-calculator':
    if installed or not any(item['applet_id'] == 0xa000 for item in applets):
        raise SystemExit('Expected AlphaWord without Calculator')
else:
    fields = ['name', 'rom_size', 'version_major', 'version_minor', 'version_revision']
    if len(installed) != 1 or any(installed[0][key] != package[key] for key in fields):
        raise SystemExit('Installed Calculator differs from the requested package')
    print('Verified installed Calculator identity, version and size')
PYTHON
    if [ "$1" = --install-disposable-calculator ]; then
        check_device bd01
        neotools applets install --yes "$2"
    fi
    exit 0
fi

neotools files read 1 -p "$work" -f before
printf ab | cmp - "$work/before"
python3 -c 'print("Transfer test\n"+"0123456789 abcdefghijklmnopqrstu\n"*40,end="")' >"$work/input"
check_device bd01
neotools files write "$work/input" 1
neotools files read 1 -p "$work" -f after
cmp "$work/input" "$work/after"
echo "Verified File 1 and exact 1334-byte readback"
