#!/usr/bin/env bash
# Flash verified self-contained Beta 2 system.img in TWRP and reboot into Android 17.
set -euo pipefail

IMG="/home/pi/p600/beta2/system.img"
EXPECTED_SHA="6186e254d6ceccc0546d356f4f42275f71b649a8248e2ce6a92a24669e0b88fe"

echo "=== 1. Verifying local Beta 2 system.img SHA-256 ==="
ACTUAL_SHA=$(sha256sum "$IMG" | awk '{print $1}')
if [ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]; then
    echo "SHA-256 MISMATCH! expected=$EXPECTED_SHA actual=$ACTUAL_SHA"
    exit 1
fi
echo "SHA-256 OK: $ACTUAL_SHA"

echo "=== 2. Waiting for TWRP recovery ==="
adb wait-for-recovery
adb shell 'umount /system /system_root /mnt/sys 2>/dev/null || true; mount | grep -E "mmcblk0p20|system" || echo "mmcblk0p20 unmounted OK"'

echo "=== 3. Pushing Beta 2 system.img (1.7 GB) to /data/local/tmp/system.img ==="
adb push "$IMG" /data/local/tmp/system.img

echo "=== 4. Flashing via /sbin/simg2img to /dev/block/mmcblk0p20 ==="
adb shell '/sbin/simg2img /data/local/tmp/system.img /dev/block/mmcblk0p20 && rm /data/local/tmp/system.img && sync'

echo "=== 5. Verifying flashed /system ext4 with TWRP e2fsck -fn ==="
adb shell 'e2fsck -fn /dev/block/mmcblk0p20'

echo "=== 6. Disabling unused cas@1.2 rc, fixing /metadata perms, clearing BCB, and rebooting ==="
adb shell 'mkdir -p /mnt/sys && mount -t ext4 -o rw /dev/block/mmcblk0p20 /mnt/sys && chmod 0771 /mnt/sys/metadata && rm -f /mnt/sys/system/vendor/etc/init/android.hardware.cas@1.2-service.rc && sync && umount /mnt/sys'
adb shell 'dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync'
adb reboot
echo "Done! Rebooting into Beta 2 Android 17."
