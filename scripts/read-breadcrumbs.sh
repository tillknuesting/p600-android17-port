#!/usr/bin/env bash
# Read Android 17 init breadcrumbs from the CACHE partition (requires TWRP running).
# Slots 0-7   : PortMark()  markers  (A..G)
# Slots 32-47 : PortKmsg()  EMERG markers (P1..P7)
set -euo pipefail
PI="${PI:-pi@raspberrypi8c}"
ssh "$PI" '
  adb devices | grep -q recovery || { echo "boot TWRP first (adb reboot recovery)"; exit 1; }
  echo "=== PortKmsg slots 32+ ==="
  adb exec-out "dd if=/dev/block/mmcblk0p19 bs=64 skip=32 count=16 2>/dev/null" | strings
  echo "=== PortMark slots 0-7 ==="
  adb exec-out "dd if=/dev/block/mmcblk0p19 bs=64 count=8 2>/dev/null" | strings
'
