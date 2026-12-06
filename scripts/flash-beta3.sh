#!/usr/bin/env bash
# Flash verified self-contained Beta 3 system.img in TWRP and reboot into Android 17.
set -euo pipefail

IMG="/home/pi/p600/beta3/system.img"
EXPECTED_SHA="63c2fec21e4e85e7126a22f80510a53db653a3e7b49cf16db99c4ee37ce5b4ed"

echo "=== 1. Verifying local Beta 3 system.img SHA-256 ==="
ACTUAL_SHA=$(sha256sum "$IMG" | awk '{print $1}')
if [ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]; then
    echo "SHA-256 MISMATCH! expected=$EXPECTED_SHA actual=$ACTUAL_SHA"
    exit 1
fi
echo "SHA-256 OK: $ACTUAL_SHA"

echo "=== 2. Waiting for TWRP recovery ==="
adb wait-for-recovery
adb shell 'for i in $(seq 1 15); do mount | grep -q " /data " && break; sleep 1; done; umount /system /system_root /mnt/sys 2>/dev/null || true; mount | grep -E "mmcblk0p20|system" || echo "mmcblk0p20 unmounted OK"'

echo "=== 3. Pushing Beta 3 system.img (1.7 GB) to /data/local/tmp/system.img ==="
adb push "$IMG" /data/local/tmp/system.img

echo "=== 4. Flashing via /sbin/simg2img to /dev/block/mmcblk0p20 ==="
adb shell '/sbin/simg2img /data/local/tmp/system.img /dev/block/mmcblk0p20 && rm /data/local/tmp/system.img && sync'

echo "=== 5. Verifying flashed /system ext4 with TWRP e2fsck -fn ==="
adb shell 'e2fsck -fn /dev/block/mmcblk0p20'

echo "=== 6. Refreshing tethering APEX ART cache, clearing BCB, and rebooting ==="
adb shell 'rm -f /data/misc/apexdata/com.android.art/dalvik-cache/arm/apex@com.android.tethering@javalib@service-connectivity.jar@classes.* /data/misc/apexdata/com.android.art/dalvik-cache/cache-info.xml 2>/dev/null || true'
adb shell 'dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync'
adb reboot
echo "Done! Rebooting into Beta 3 Android 17."
