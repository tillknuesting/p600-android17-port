# Development Notes, Tricks & Iteration Playbook (`SM-P600` / Android 17)

This document captures the practical engineering tricks, fast-iteration workflows, debugging techniques, and hard-won hardware/kernel 3.4 survival rules used to bring up **Android 17 (LineageOS 24.0)** on the 2013 **Samsung Galaxy Note 10.1 2014 Edition (`SM-P600` / `n1awifi`)** without a UART serial cable.

---

## 1. Hands-Free TWRP Iteration Loop (Zero Physical Button Presses)

Once a working `boot.img` is installed and TWRP lives on `RECOVERY` (`mmcblk0p10`), you almost never need Download Mode (`heimdall`) or manual button combos again.

### Automatic Android → TWRP → Flash → Android cycle
1. **Reboot straight into TWRP from Android:**
   ```bash
   adb reboot recovery
   adb wait-for-recovery
   ```
2. **Unmount `/system` before raw flashing or mounting manually:**
   ```bash
   adb shell 'umount /system /system_root /mnt/sys 2>/dev/null || true'
   ```
3. **Flash `boot.img` and/or sparse `system.img` directly from TWRP:**
   ```bash
   # Boot image (raw dd to mmcblk0p9)
   adb push boot.img /data/local/tmp/boot.img
   adb shell 'dd if=/data/local/tmp/boot.img of=/dev/block/mmcblk0p9 bs=4096 && rm /data/local/tmp/boot.img && sync'

   # System image (sparse -> raw ext4 on mmcblk0p20)
   adb push system.img /data/local/tmp/system.img
   adb shell '/sbin/simg2img /data/local/tmp/system.img /dev/block/mmcblk0p20 && rm /data/local/tmp/system.img && sync'
   ```
4. **Always verify ext4 integrity before booting:**
   ```bash
   adb shell 'e2fsck -fn /dev/block/mmcblk0p20'
   ```
5. **CRITICAL TRICK — Clear the BCB (`mmcblk0p11`) before rebooting!**
   Samsung's bootloader checks the Bootloader Control Block on `/dev/block/mmcblk0p11` (`MISC`/`PARAM`). If `adb reboot recovery` or a failed boot left a `boot-recovery` command there, `adb reboot` will loop straight back into TWRP. Clearing the first 4 KB guarantees a clean boot into Android:
   ```bash
   adb shell 'dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync'
   adb reboot
   ```

### Partition Map Quick Reference (`SM-P600` / `n1awifi`)
| Partition | Block Device | Notes |
|---|---|---|
| `BOOT` | `/dev/block/mmcblk0p9` | Kernel 3.4.113 + Android 17 ramdisk (~5.8 MB) |
| `RECOVERY` | `/dev/block/mmcblk0p10` | **Strictly 8 MB max!** Keep TWRP here — Android 17 Lineage Recovery is ~13.7 MB and will not fit |
| `MISC` / BCB | `/dev/block/mmcblk0p11` | Clear first 4096 bytes to exit recovery boot loops |
| `CACHE` | `/dev/block/mmcblk0p19` | Also used as scratch storage for early-boot breadcrumb probes |
| `SYSTEM` | `/dev/block/mmcblk0p20` | 2.4 GB ext4 root-as-system (`system-as-root`) |
| `USERDATA` | `/dev/block/mmcblk0p21` | `/data` (also holds `/data/local/tmp` for staging `system.img` in TWRP) |

### TWRP BusyBox Quirks
- **No heredocs (`cat << 'EOF'`):** TWRP's BusyBox shell fails or hangs on heredocs over `adb shell`. Always generate/edit config files locally on the host and `adb push` them.
- **Avoid `rm -rf` on mounted partitions:** Prefer targeted `rm` / `rmdir` or `find ... -delete`.
- **Always `sync && umount /mnt/sys`** before calling `adb reboot` after any R/W edit to `/system`.

---

## 2. Enabling Live R/W `/system` Edits (`BOARD_EXT4_SHARE_DUP_BLOCKS := false`)

By default, modern AOSP builds `system.img` with ext4 deduplication (`shared_blocks`), which makes the filesystem **strictly read-only** when mounted in TWRP (forcing a full 1.7 GB reflash for every 10 KB config tweak).

Setting in `BoardConfigCommon.mk`:
```makefile
BOARD_EXT4_SHARE_DUP_BLOCKS := false
```
eliminates `shared_blocks` completely, allowing:
- Instant R/W mounting in TWRP:
  ```bash
  adb shell 'mkdir -p /mnt/sys && mount -t ext4 -o rw /dev/block/mmcblk0p20 /mnt/sys'
  ```
- Clean `e2fsck -fn /dev/block/mmcblk0p20` verification on every flash.

---

## 3. Sub-Minute Surgical Iteration vs. Full `systemimage` Rebuilds

### Fast Path (~90 seconds end-to-end)
When iterating on a single C++ HAL binary, shared library (`.so`), `.rc` init script, XML config (`mixer_paths_0.xml`, `media_codecs.xml`), or non-bootclasspath binary:
1. Build just the module on the build VM:
   ```bash
   m -j24 android.hardware.camera.provider-service.exynos5420
   # or: m -j24 libsfplugin_ccodec libinputflinger
   ```
2. Pull the single binary (`scp` from `out/target/product/n1awifi/system/...`).
3. Reboot tablet to TWRP (`adb reboot recovery && adb wait-for-recovery`).
4. Mount `/dev/block/mmcblk0p20` R/W at `/mnt/sys`, `adb push` the binary to `/mnt/sys/system/...`, set permissions (`chmod 0755` / `0644`), `sync && umount /mnt/sys`, clear BCB (`mmcblk0p11`), and `adb reboot`.

### When You MUST Rebuild Full `systemimage`
Do **not** hot-push a single `.jar` if it belongs to the **bootclasspath** or a **Mainline APEX** (`framework.jar`, `services.jar`, `framework-connectivity.jar` inside `com.android.tethering.apex`, `framework-wifi.jar` inside `com.android.wifi.apex`, `ServiceWifiResources`, etc.). ART pre-compiles `system/framework/arm/boot*.{art,oat,vdex}` against exact JAR checksums, and mismatched boot images cause bootloops or dexopt crashes. Always run:
```bash
export WITH_ADB_INSECURE=true
source build/envsetup.sh
lunch lineage_n1awifi-cp2a-userdebug
m -j24 systemimage
```
*(Note: use **`cp2a`**, not `bp2a`, for Android 17 / LineageOS 24.0.)*

### Fast Compressed Image Pulls (`zstd`)
A 1.7 GB sparse `system.img` compresses to ~600–700 MB on the fly with multi-threaded `zstd`, cutting SSH pull time from minutes to ~20 seconds:
```bash
ssh build-vm 'zstd -T0 -3 -c ~/android/lineage/out/target/product/n1awifi/system.img' \
  | zstd -d -o /home/pi/p600/beta2/system.img
```

---

## 4. Critical USB ADB & Kernel 3.4 Rules

### NEVER run `adb root` on booted Android 17!
On Linux 3.4's `android_usb` gadget driver, restarting `adbd` via `adb root` tears down the USB gadget and fails to re-enumerate cleanly, dropping the ADB connection until you physically unplug/replug or reboot the tablet.

**Solution:** Always bake insecure root ADB into development/userdebug builds:
```bash
export WITH_ADB_INSECURE=true
```
This sets `ro.adb.secure=0` and starts `adbd` directly as `uid=0 (root)` on boot, so every `adb shell` command already has root privileges without ever calling `adb root`.

### Distinguishing Kernel Panics from Android Soft Reboots
When the tablet appears to "reboot", always check both `uptime` and `logcat -b crash` right after ADB returns:
```bash
adb shell 'uptime; pidof system_server'
adb logcat -b crash -d
```
- **Hard reboot / kernel panic:** `uptime` resets to `0 min`. Reboot to TWRP and inspect `/proc/last_kmsg` (or `/sys/fs/pstore/`) immediately!
- **Soft reboot (`system_server` crash):** `uptime` keeps climbing (e.g., `up 2:25`), only Zygote/`system_server` restarted. `logcat -b crash -d` will contain the exact Java/native stack trace (this is how we caught the `BpfNetMapsUtils.java:273` NPE → `Lost network stack` browser crash in seconds).

---

## 5. Early-Boot Debugging Without UART (Assembly Breadcrumbs)

During initial bring-up (when kernel 3.4 ran PID 1 `/init` with no framebuffer and no USB), standard debugging tools were blind. We solved this with tiny position-independent ARM32 assembly probes (`tools/probe.S`, `tools/stub*.S`, `tools/dumplog.S`):
- **How it works:** Assemble a ~200-byte static ARM32 binary with raw Linux EABI syscalls (`mknod`, `open`, `lseek`, `write`), pack it as `/init` (or wrap real `/init` as a parent/tracer), and write human-readable breadcrumb markers + exact `errno`/exit-status bytes to an unused sector of `/dev/block/mmcblk0p19` (`CACHE`, e.g., offset `2048`).
- **Reading results:** Boot into TWRP and run `./scripts/read-breadcrumbs.sh` (`dd` + `hexdump -C` on `/dev/block/mmcblk0p19`).
- **Lesson learned:** This immediately proved kernel 3.4 lacked `devtmpfs` (init was failing with exit 127 because `/dev/block/mmcblk0p20` didn't exist yet in first-stage init) and let us trace `first_stage_init`, `selinux`, `cgroups`, and `ueventd` line by line without opening the tablet chassis.

---

## 6. Remote UI Inspection & Automated Hardware Verification via ADB

You can verify almost every hardware subsystem remotely over USB ADB without touching the screen:
- **Visual verification (UI, Settings, camera aspect ratio, browser rendering):**
  ```bash
  adb exec-out screencap -p > /tmp/screen.png
  ```
- **Input simulation & UI hierarchy:**
  ```bash
  adb shell input tap <x> <y>
  adb shell input swipe <x1> <y1> <x2> <y2> 250
  adb shell uiautomator dump /sdcard/ui.xml && adb shell cat /sdcard/ui.xml
  ```
- **Display refresh & scroll jank benchmarks:**
  ```bash
  adb shell dumpsys SurfaceFlinger --latency
  adb shell dumpsys gfxinfo com.android.settings
  ```
- **Wi-Fi (2.4 GHz & 5 GHz) provisioning & verification:**
  ```bash
  adb shell cmd wifi status
  adb shell cmd wifi list-scan-results
  adb shell cmd wifi connect-network "<SSID>" wpa2 "<PASSWORD>"
  adb shell dumpsys wifi | grep -E "wifi_native_supported_sta_bands|mWifiInfo|Frequency"
  adb shell ping -c 4 1.1.1.1
  ```
- **Audio pipeline & Wolfson `WM5102` mixer verification:**
  ```bash
  adb shell dumpsys media.audio_flinger | grep -E "Output thread|Standby|Sample rate|Channel"
  adb shell tinymix   # inspect active SPKOUTL/R & AIF1RX routes
  adb logcat -d | grep -i audio_route
  ```
- **Camera recording & MediaStore/Gallery verification:**
  ```bash
  adb shell ls -lh /sdcard/DCIM/Camera/
  adb shell content query --uri content://media/external/video/media \
    --projection _id:_display_name:_size:duration:width:height:is_pending
  ```
- **Thermal / Low-Voltage Sag Guard telemetry:**
  ```bash
  adb shell 'cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/voltage_now'
  adb shell 'cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq'
  adb logcat -d -s ExynosThermalHAL
  ```
- **Browser / NetworkStack stability check (verifying zero soft-reboots):**
  ```bash
  BEFORE=$(adb shell 'pidof system_server; pidof com.android.networkstack.process')
  adb shell am start -a android.intent.action.VIEW -d "https://example.com" org.lineageos.jelly
  sleep 20
  AFTER=$(adb shell 'pidof system_server; pidof com.android.networkstack.process')
  adb logcat -b crash -d
  ```

---

## 7. Cloud Build VM Cost & State Hygiene

Android 17 builds comfortably on an on-demand 24-vCPU GCP VM (`aosp-build`) backed by a persistent 400 GB SSD holding `~/android/lineage` and warm build artifacts:
- **Start only when compiling; stop (`TERMINATED`) immediately after pulling images.** Incremental `m -j24 systemimage` takes ~7–10 minutes; single-module builds take 15–45 seconds.
- **Never delete or recreate the VM/disk** — keeping `out/` warm turns 3-hour clean builds into quick incremental builds.
- **Always bake live-tested fixes back into the VM source tree** before cutting a release image so `system.img` is 100% reproducible from a single `m -j24 systemimage` run.

---

## 8. Reusable Patterns for Porting Modern Android to Kernel 3.4

If you ever port another legacy kernel-3.4 device (Exynos 5420 or similar) to Android 16/17+, these six architectural patterns solved the vast majority of blockers:

1. **No `devtmpfs` in first-stage init:** Manually `mknod` essential `/dev/block/*` nodes (and mount `/metadata` or bake `/metadata` via `BOARD_ROOT_EXTRA_FOLDERS`) before `DoFirstStageMount`.
2. **SELinux policy compatibility:** Kernel 3.4 rejects Android 17 `AVTAB_XPERMS_NLMSG` extended permissions; strip unsupported policy ops during build / run Permissive on 3.4.
3. **No `__NR_bpf` (eBPF) anywhere in the stack:** Do not just stub `netbpfload` — also null-guard every `.getValue(...).val` dereference in `packages/modules/Connectivity` (`BpfNetMapsUtils.java` and `BpfNetMaps.java`), because once Wi-Fi validates, `TcpSocketTracker.pollSocketsInfo()` calls into `BpfNetMapsUtils` on the very first live TCP socket and kills `com.android.networkstack.process` (causing a `system_server` `Lost network stack` soft reboot!).
4. **Broadcom `bcmdhd` Wi-Fi on Android 17:** Bring `wlan0` UP (triggering firmware download) and call `clearWiphyInfoCaches()` *before* `getWiphyInfo()` in `Nl80211Native.setupInterfaceForClientMode()`; omit `NL80211_ATTR_SCAN_FLAGS` when `scanFlags == 0`; set `config_wifi5ghzSupport=true`; make `IFA_FLAGS` optional in `RtNetlinkAddressMessage.parse()`; add `setIPv4Address()` fallback in `IpClient.java`.
5. **Codec2 + Kernel 3.4 `VM_IO | VM_PFNMAP` ION buffers:** Kernel 3.4's FUSE/file `write()` returns `EFAULT` (`Bad address`) when `MediaMuxer` / Media3 `Mp4Writer` passes a mmap'd Codec2 ION linear output buffer directly to `write()`. Copying linear encoder output into a normal heap `LocalLinearBuffer` inside `LinearOutputBuffers::wrap()` (`CCodecBuffers.cpp`) fixes video recording cleanly across all apps.
6. **Lightweight Custom AIDL HALs over Legacy Kernel Sysfs / HAL1:** Rather than trying to revive deprecated HIDL 1.0/2.0 wrappers that Android 17 dropped, writing compact native C++ AIDL HALs directly against existing Exynos 5420 sysfs/HAL1 interfaces (Lights V2, Vibrator V2, ConsumerIR V1, Thermal V3 with aged-battery voltage-sag guard, and Camera Provider V1 wrapping Samsung's Exynos HAL1) is cleaner, smaller, and far easier to maintain.
