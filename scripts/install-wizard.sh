#!/usr/bin/env bash
# Interactive Setup & Flash Wizard for LineageOS 24.0 (Android 17) Beta 3
# Target: Samsung Galaxy Note 10.1 2014 Edition Wi-Fi (SM-P600 / n1awifi ONLY)
set -euo pipefail

EXPECTED_BOOT_SHA="8efdaca3d64b0600c321956f728aeb4fe87a53ede8c2910e4a1086e60a385b57"
EXPECTED_SYSTEM_SHA="63c2fec21e4e85e7126a22f80510a53db653a3e7b49cf16db99c4ee37ce5b4ed"

IMG_DIR="${1:-.}"
BOOT_IMG="$IMG_DIR/boot.img"
SYSTEM_IMG="$IMG_DIR/system.img"

echo "=================================================================="
echo " LineageOS 24.0 (Android 17) Beta 3 — SM-P600 (n1awifi) Installer"
echo "=================================================================="
echo "WARNING: For SM-P600 (n1awifi / Wi-Fi) ONLY!"
echo "Do NOT flash on SM-P605 (LTE) or SM-P601 (3G)."
echo ""

command -v adb >/dev/null 2>&1 || { echo "ERROR: 'adb' not found in PATH."; exit 1; }
command -v sha256sum >/dev/null 2>&1 || { echo "ERROR: 'sha256sum' not found in PATH."; exit 1; }

if [ ! -f "$BOOT_IMG" ] || [ ! -f "$SYSTEM_IMG" ]; then
    echo "ERROR: Could not find boot.img and system.img in: $IMG_DIR"
    echo "Usage: $0 [path-to-folder-containing-boot.img-and-system.img]"
    exit 1
fi

echo "[1/7] Verifying SHA-256 checksums..."
ACTUAL_BOOT_SHA=$(sha256sum "$BOOT_IMG" | awk '{print $1}')
ACTUAL_SYSTEM_SHA=$(sha256sum "$SYSTEM_IMG" | awk '{print $1}')

if [ "$ACTUAL_BOOT_SHA" != "$EXPECTED_BOOT_SHA" ]; then
    echo "ERROR: boot.img SHA-256 mismatch!"
    echo "  Expected: $EXPECTED_BOOT_SHA"
    echo "  Actual:   $ACTUAL_BOOT_SHA"
    exit 1
fi
if [ "$ACTUAL_SYSTEM_SHA" != "$EXPECTED_SYSTEM_SHA" ]; then
    echo "ERROR: system.img SHA-256 mismatch!"
    echo "  Expected: $EXPECTED_SYSTEM_SHA"
    echo "  Actual:   $ACTUAL_SYSTEM_SHA"
    exit 1
fi
echo "  boot.img   OK ($ACTUAL_BOOT_SHA)"
echo "  system.img OK ($ACTUAL_SYSTEM_SHA)"

echo ""
echo "[2/7] Checking connected tablet over ADB..."
echo "  Connect your SM-P600 via USB (either booted in Android with ADB enabled, or in TWRP recovery)."
STATE=$(adb get-state 2>/dev/null || true)
if [ "$STATE" = "device" ]; then
    DEV=$(adb shell getprop ro.product.device 2>/dev/null | tr -d '\r')
    echo "  Detected Android device: $DEV"
    if [ "$DEV" != "n1awifi" ]; then
        echo "ERROR: Expected device 'n1awifi' (SM-P600), got '$DEV'. Aborting!"
        exit 1
    fi
    echo "  Rebooting tablet into TWRP recovery..."
    adb reboot recovery
    adb wait-for-recovery
elif [ "$STATE" = "recovery" ]; then
    echo "  Already in TWRP recovery."
else
    echo "  Waiting for TWRP recovery (boot manually with Power + Vol Up + Home if needed)..."
    adb wait-for-recovery
fi

REC_DEV=$(adb shell getprop ro.product.device 2>/dev/null | tr -d '\r')
echo "  TWRP device: $REC_DEV"
if [ -n "$REC_DEV" ] && [ "$REC_DEV" != "n1awifi" ] && [ "$REC_DEV" != "lt03wifi" ]; then
    echo "WARNING: TWRP reports ro.product.device='$REC_DEV'."
    read -r -p "Are you 100% sure this is an SM-P600 (n1awifi)? [y/N] " CONFIRM_DEV
    [[ "$CONFIRM_DEV" =~ ^[Yy]$ ]] || { echo "Aborted."; exit 1; }
fi

echo ""
echo "[3/7] Choose installation mode:"
echo "  1) Clean Install (RECOMMENDED if coming from another ROM — wipes Data & Cache,"
echo "     boots fresh into the Android 17 / LineageOS Setup Wizard)"
echo "  2) Dirty Upgrade (keeps existing /data — ONLY if upgrading from Beta 1/2/3)"
read -r -p "Select [1/2]: " MODE

if [ "$MODE" != "1" ] && [ "$MODE" != "2" ]; then
    echo "Invalid selection. Aborting."
    exit 1
fi

echo ""
echo "[4/7] Preparing partitions in TWRP..."
adb shell 'umount /system /system_root /mnt/sys 2>/dev/null || true'
adb shell 'for i in $(seq 1 15); do mount | grep -q " /data " && break; sleep 1; done'

if [ "$MODE" = "1" ]; then
    echo "  Wiping /cache and /data (preserving internal storage /data/media if desired? No — full factory reset recommended)..."
    read -r -p "  Confirm FULL factory reset of /data and /cache? (ALL apps/data will be erased) [y/N] " WIPE_OK
    [[ "$WIPE_OK" =~ ^[Yy]$ ]] || { echo "Aborted."; exit 1; }
    adb shell 'twrp wipe cache && twrp wipe data' || {
        echo "  NOTE: If 'twrp wipe' did not run, please wipe Data & Cache in TWRP UI now, then press Enter."
        read -r
    }
fi

adb shell 'mkdir -p /data/local/tmp'

echo ""
echo "[5/7] Flashing boot.img (5.8 MB) to BOOT (/dev/block/mmcblk0p9)..."
adb push "$BOOT_IMG" /data/local/tmp/boot.img
adb shell 'dd if=/data/local/tmp/boot.img of=/dev/block/mmcblk0p9 bs=4096 && rm /data/local/tmp/boot.img && sync'

echo ""
echo "[6/7] Pushing & flashing system.img (1.7 GB) to SYSTEM (/dev/block/mmcblk0p20)..."
echo "  (This takes ~2–3 minutes over USB 2.0)"
adb push "$SYSTEM_IMG" /data/local/tmp/system.img
adb shell '/sbin/simg2img /data/local/tmp/system.img /dev/block/mmcblk0p20 && rm /data/local/tmp/system.img && sync'

echo ""
echo "[7/7] Verifying ext4 integrity, refreshing APEX ART cache, clearing BCB, and rebooting..."
adb shell 'e2fsck -fn /dev/block/mmcblk0p20'
adb shell 'rm -f /data/misc/apexdata/com.android.art/dalvik-cache/arm/apex@com.android.tethering@javalib@service-connectivity.jar@classes.* /data/misc/apexdata/com.android.art/dalvik-cache/cache-info.xml 2>/dev/null || true'
adb shell 'dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync'
adb reboot

echo ""
echo "=================================================================="
echo " Flash Complete! Rebooting into LineageOS 24.0 (Android 17)..."
echo " First boot takes ~45–60 seconds and launches the Setup Wizard."
echo "=================================================================="
