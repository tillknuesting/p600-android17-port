#!/usr/bin/env bash
# Restore the tablet to working Android 13 (boot + TWRP recovery + cleared BCB).
# Requires the tablet in DOWNLOAD mode and heimdall on the Pi.
set -euo pipefail
PI="${PI:-pi@raspberrypi8c}"
ssh "$PI" '
  cd ~/p600
  [ -f zeros.bin ] || dd if=/dev/zero of=zeros.bin bs=4096 count=1
  heimdall detect
  heimdall flash --BOOT restore/boot.img --RECOVERY twrp-n1awifi.img --OTA zeros.bin
'
echo "Wait for boot; if it stalls at the boot animation, from TWRP run:"
echo "  twrp wipe cache && twrp wipe data    # /data/media is preserved"
