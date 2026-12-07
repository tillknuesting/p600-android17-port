#!/usr/bin/env bash
# Package verified Beta 3 boot.img + system.img into a TWRP-flashable ZIP
# compatible with TWRP 3.5.0 through 3.7.0+ (no ADB required, no ZIP64, zero temp space).
set -euo pipefail

IN_DIR="${1:-/home/pi/p600/beta3}"
OUT_ZIP="${2:-$IN_DIR/lineage-24.0-20261206-UNOFFICIAL-n1awifi-beta3.zip}"
WORK_DIR="$IN_DIR/.twrp_zip_work_$$"
trap 'rm -rf "$WORK_DIR"' EXIT

BOOT_IMG="$IN_DIR/boot.img"
SYSTEM_IMG="$IN_DIR/system.img"

[ -f "$BOOT_IMG" ] || { echo "Missing $BOOT_IMG"; exit 1; }
[ -f "$SYSTEM_IMG" ] || { echo "Missing $SYSTEM_IMG"; exit 1; }

mkdir -p "$WORK_DIR/META-INF/com/google/android"

echo "=== [1/3] Unsparsing system.img & checking ext4 integrity ==="
simg2img "$SYSTEM_IMG" "$WORK_DIR/system.raw.img"
e2fsck -fn "$WORK_DIR/system.raw.img"
RAW_BYTES=$(stat -c%s "$WORK_DIR/system.raw.img")
CHUNK_SIZE=268435456
PART_COUNT=$(( (RAW_BYTES + CHUNK_SIZE - 1) / CHUNK_SIZE ))
PARTS=""
for i in $(seq 0 $((PART_COUNT - 1))); do
    PARTS="$PARTS $(printf 'system.part.%02d' "$i")"
done
PARTS="${PARTS# }"
echo "  system.raw.img: $RAW_BYTES bytes -> $PART_COUNT chunks ($PARTS)"

echo "=== [2/3] Writing TWRP update-binary & updater-script ==="
cat > "$WORK_DIR/META-INF/com/google/android/updater-script" <<'EOF'
# Dummy updater-script; flashing is performed by update-binary.
EOF

cat > "$WORK_DIR/META-INF/com/google/android/update-binary" <<EOF
#!/sbin/sh
# TWRP Flashable Installer — LineageOS 24.0 (Android 17) Beta 3 for SM-P600 (n1awifi)
# Compatible with TWRP 3.5.0 through 3.7.0+ (streams directly to block devices, zero temp space)

OUTFD="\$2"
ZIPFILE="\$3"

ui_print() {
    echo "ui_print \$1" > "/proc/self/fd/\$OUTFD"
    echo "ui_print" > "/proc/self/fd/\$OUTFD"
}

set_progress() {
    echo "set_progress \$1" > "/proc/self/fd/\$OUTFD"
}

abort() {
    ui_print "ERROR: \$1"
    ui_print "Installation aborted."
    exit 1
}

ui_print "================================================"
ui_print " LineageOS 24.0 (Android 17) Beta 3 — SM-P600"
ui_print " Target: n1awifi (Exynos 5420 Wi-Fi ONLY)"
ui_print "================================================"
set_progress 0.02

# 1. Verify target device (allow SM-P600 Wi-Fi TWRP codenames only)
DEV1=\$(getprop ro.product.device 2>/dev/null)
DEV2=\$(getprop ro.build.product 2>/dev/null)
ui_print "Detected recovery device: \${DEV1:-unknown} / \${DEV2:-unknown}"
DEVICE_OK=0
for d in "\$DEV1" "\$DEV2"; do
    case "\$d" in
        n1awifi|lt03wifi|lt03wifiue)
            DEVICE_OK=1
            ;;
    esac
done
if [ "\$DEVICE_OK" != "1" ]; then
    abort "This package is for SM-P600 Wi-Fi (n1awifi/lt03wifi) ONLY! Detected: \$DEV1 / \$DEV2"
fi

# 2. Locate block devices
SYS_DEV="/dev/block/platform/dw_mmc.0/by-name/SYSTEM"
[ -e "\$SYS_DEV" ] || SYS_DEV="/dev/block/bootdevice/by-name/SYSTEM"
[ -e "\$SYS_DEV" ] || SYS_DEV="/dev/block/mmcblk0p20"

BOOT_DEV="/dev/block/platform/dw_mmc.0/by-name/BOOT"
[ -e "\$BOOT_DEV" ] || BOOT_DEV="/dev/block/bootdevice/by-name/BOOT"
[ -e "\$BOOT_DEV" ] || BOOT_DEV="/dev/block/mmcblk0p9"

OTA_DEV="/dev/block/platform/dw_mmc.0/by-name/OTA"
[ -e "\$OTA_DEV" ] || OTA_DEV="/dev/block/bootdevice/by-name/OTA"
[ -e "\$OTA_DEV" ] || OTA_DEV="/dev/block/mmcblk0p11"

[ -e "\$SYS_DEV" ] || abort "SYSTEM block device not found!"
[ -e "\$BOOT_DEV" ] || abort "BOOT block device not found!"

# 3. Unmount /system cleanly before raw block write
ui_print "Unmounting /system..."
umount /system 2>/dev/null || true
umount /system_root 2>/dev/null || true
umount /mnt/sys 2>/dev/null || true
umount /mnt/system 2>/dev/null || true
set_progress 0.05

# 4. Flash boot.img to BOOT
ui_print "Flashing boot.img to BOOT..."
unzip -p "\$ZIPFILE" boot.img > "\$BOOT_DEV" || abort "Failed writing boot.img to \$BOOT_DEV!"
sync
set_progress 0.10

# 5. Stream system chunks directly to SYSTEM (zero temp storage required)
ui_print "Flashing Beta 3 system image (${PART_COUNT} chunks)..."
ui_print "This takes ~60-90 seconds, please wait..."
PARTS="${PARTS}"
(
    idx=0
    for p in \$PARTS; do
        idx=\$((idx + 1))
        ui_print "  Writing chunk \$idx/${PART_COUNT} (\$p)..."
        unzip -p "\$ZIPFILE" "\$p" || exit 1
        prog=\$(awk "BEGIN { printf \"%.2f\", 0.10 + (0.78 * \$idx / ${PART_COUNT}) }" 2>/dev/null || echo "0.50")
        set_progress "\$prog"
    done
) > "\$SYS_DEV" || abort "Failed writing system image to \$SYS_DEV!"
sync
set_progress 0.90

# 6. Verify ext4 filesystem integrity on SYSTEM
ui_print "Verifying /system ext4 filesystem..."
if command -v e2fsck >/dev/null 2>&1; then
    e2fsck -fn "\$SYS_DEV" >/dev/null 2>&1 || abort "e2fsck failed on \$SYS_DEV! Please re-download and re-flash."
    ui_print "  e2fsck passed (0 errors)."
else
    ui_print "  e2fsck not present in recovery; skipping check."
fi
set_progress 0.95

# 7. Clear stale tethering APEX ART cache for Beta 1/2 dirty upgrades
if [ -d /data/misc/apexdata/com.android.art/dalvik-cache ]; then
    ui_print "Refreshing tethering APEX ART cache..."
    rm -f /data/misc/apexdata/com.android.art/dalvik-cache/arm/apex@com.android.tethering@javalib@service-connectivity.jar@classes.* 2>/dev/null || true
    rm -f /data/misc/apexdata/com.android.art/dalvik-cache/cache-info.xml 2>/dev/null || true
fi

# 8. Clear BCB (prevents Samsung recovery boot loops)
if [ -e "\$OTA_DEV" ]; then
    dd if=/dev/zero of="\$OTA_DEV" bs=4096 count=1 >/dev/null 2>&1 || true
fi
sync
set_progress 1.00

ui_print "================================================"
ui_print " Beta 3 installation complete!"
ui_print " - Coming from another ROM: Wipe Data & Cache"
ui_print " - Upgrading from Beta 1/2: Reboot System now"
ui_print "================================================"
exit 0
EOF
chmod 0755 "$WORK_DIR/META-INF/com/google/android/update-binary"

echo "=== [3/3] Building standard PKZIP 2.0 archive (no ZIP64, <=256 MiB chunks) ==="
python3 - "$WORK_DIR" "$BOOT_IMG" "$OUT_ZIP" "$CHUNK_SIZE" <<'PY'
import os, sys, zipfile

work_dir, boot_img, out_zip, chunk_size = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
if os.path.exists(out_zip):
    os.remove(out_zip)

with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=False) as z:
    def add_bytes(data, arcname, mode=0o644):
        zi = zipfile.ZipInfo(arcname, date_time=(2026, 12, 6, 0, 0, 0))
        zi.compress_type = zipfile.ZIP_DEFLATED
        zi.external_attr = (0o100000 | mode) << 16
        z.writestr(zi, data)

    for rel, mode in [
        ("META-INF/com/google/android/update-binary", 0o755),
        ("META-INF/com/google/android/updater-script", 0o644),
    ]:
        with open(os.path.join(work_dir, rel), "rb") as f:
            add_bytes(f.read(), rel, mode)
    with open(boot_img, "rb") as f:
        add_bytes(f.read(), "boot.img", 0o644)

    with open(os.path.join(work_dir, "system.raw.img"), "rb") as f:
        idx = 0
        while True:
            buf = f.read(chunk_size)
            if not buf:
                break
            name = f"system.part.{idx:02d}"
            print(f"  Compressing {name} ({len(buf) / 1048576:.1f} MiB)...", flush=True)
            add_bytes(buf, name, 0o644)
            idx += 1

print(f"Built {out_zip}: {os.path.getsize(out_zip) / 1048576:.1f} MiB")
PY

ls -lh "$OUT_ZIP"
sha256sum "$OUT_ZIP"
