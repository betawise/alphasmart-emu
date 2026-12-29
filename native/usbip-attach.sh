#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run on the Linux USB/IP client. Each firmware mode change drops the import.
set -eu
host=${1:-127.0.0.1}
port=${2:-3240}

alphasmart() {
    for device in /sys/bus/usb/devices/*; do
        [ -f "$device/idVendor" ] || continue
        if read -r vendor < "$device/idVendor" && [ "$vendor" = 081e ]; then
            echo "$device"
        fi
    done
}

if [ -n "$(alphasmart)" ]; then
    echo "Disconnect other AlphaSmart devices before importing." >&2
    exit 1
fi
while :; do
    usbip --tcp-port "$port" attach -r "$host" -b 1-1
    attempts=0
    while [ -z "$(alphasmart)" ]; do
        attempts=$((attempts+1))
        if [ "$attempts" -ge 100 ]; then
            echo "USB/IP import did not enumerate an AlphaSmart" >&2
            exit 1
        fi
        sleep .05
    done
    device=$(alphasmart)
    case "$(readlink -f "$device")" in
        */vhci_hcd.*/*) ;;
        *) echo "Unexpected USB device path" >&2; exit 1 ;;
    esac
    echo "Imported 081e:$(cat "$device/idProduct") on $device"
    while [ -e "$device/idVendor" ]; do sleep .05; done
done
