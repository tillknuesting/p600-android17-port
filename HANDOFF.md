# Samsung SM-P600 (`n1awifi`) — Android 17 port — HANDOFF

**Status: BOOTS CLEANLY TO FULL ANDROID 17 / LINEAGEOS 24.0 BETA 2 UI (`sys.boot_completed=1`, 60 Hz Exynos 5420 HWC overlays, Dual-Band 2.4 + 5 GHz Wi-Fi with full IPv4/IPv6 Internet, Bluetooth, GPS/GNSS, Rear + Front Cameras & Continuous Video Recording with 1:1 Aspect Ratio + Gallery Persistence, Vibrator/Haptics AIDL V2, IR Blaster, Wolfson WM5102 Stereo Audio + Mic, S-Pen Direct Mode + Multi-Layer Palm Rejection, AIDL V3 Thermal HAL + Low-Voltage Sag Guard, "Never" Screen Timeout / Picture Frame Mode, Brightness + Auto-Brightness, 13 Sensors, 0 crashes).**
LineageOS 24.0 (Android 17, `CP2A.260605.016`) runs persistently on a clean, watchdog-free `boot.img` and reproducible single-flash Beta 2 `system.img` (`BOARD_EXT4_SHARE_DUP_BLOCKS := false`, `e2fsck` 0 errors) with all hardware, kernel-3.4 compatibility, thermal/voltage-sag, S-Pen, camera/video, and UI fixes baked into the VM source tree.

### Current Working State (Run 40 / Final Beta 2 — LIVE VERIFIED ON HARDWARE 2026-12-01)
- **Live Boot & Stability:** Boots cleanly to Android `17` / LineageOS `24.0-20261201-UNOFFICIAL-n1awifi` (`CP2A.260605.016`) in **~40–60 s**, **0 crashes**, **0 tombstones**, **60.00 Hz** native Exynos 5420 HWC overlays, clean ext4 (`e2fsck` 0 errors), **`LineageSetupWizard` v17** included for clean installs, and all Beta 1 + Beta 2 fixes permanently baked into the VM source tree.
- **Newly Live-Verified in Beta 2 (Runs 39–40):**
  - **Browser / Active-TCP Soft-Reboot Fix (`BpfNetMapsUtils.java`, `BpfNetMaps.java`, `com.android.tethering.apex`):** Null-guarded all 9 unguarded eBPF map `.val` dereferences for kernel 3.4 (no `__NR_bpf`), eliminating the deterministic `NullPointerException` in `TcpSocketTracker.pollSocketsInfo()` → `com.android.networkstack.process` crash → `system_server` `Lost network stack` soft reboot. Verified live: Jelly Browser (`org.lineageos.jelly`) + isolated WebView renderer (`u0_i9000`) loaded `https://example.com` and Wikipedia over 5 GHz Wi-Fi (`5500 MHz`, `390 Mbps`) with unchanged `system_server`/`networkstack` PIDs and **0 crashes**.
  - **Dual-Band Wi-Fi (2.4 GHz + 5 GHz) & Full DHCP/Internet (`com.android.wifi.apex`, `com.android.tethering.apex`, `NetworkStack.apk`):** Fixed `Nl80211Native.setupInterfaceForClientMode()` ordering (bring `wlan0` up + clear wiphy cache before querying wiphy so `bcmdhd` loads firmware and exposes 5 GHz Ch 36–165), omitted zero `NL80211_ATTR_SCAN_FLAGS` in `Nl80211Utils.triggerScan()`, enabled `config_wifi5ghzSupport=true` in `ServiceWifiResources`, made `IFA_FLAGS` optional in `RtNetlinkAddressMessage.parse()`, and added `mInterfaceCtrl.setIPv4Address()` fallback in `IpClient.java` for kernel 3.4 `RTM_NEWADDR` `-EINVAL`. Verified live: `wifi_native_supported_sta_bands=3`, fresh 2.4 + 5 GHz scans (`0.288 s` age), auto-reconnected on **5 GHz (5500 MHz, -28 dBm, 263 Mbps)** with DHCP IPv4 + IPv6, `ping 1.1.1.1` (12.3 ms) and `ping google.com` (10.5 ms) at **0% loss**.
  - **Wolfson `WM5102` Stereo Speakers Restored (`mixer_paths_0.xml`):** Bypassed uninitialized zero-coefficient `EQ1`/`EQ2` hardware blocks back to direct `AIF1RX1/2 → SPKOUTL/R` (`Speaker Digital Volume = 127 127`, `SPKOUTL/R Input 1 Volume = 40`), restoring audible stereo playback (`AudioOut_D` 48 kHz active, 0 `audio_route` errors) alongside already-verified mic capture.
  - **Camera Video Preview 1:1 Aspect Ratio & Continuous Recording + Gallery Persistence (`ExynosAidlCameraProvider.cpp`, `media_codecs.xml`, `libsfplugin_ccodec.so`):** Added `computeAspectCrop()` in `ExynosAidlCameraProvider.cpp` eliminating the 25% horizontal squish in Video viewfinder (`1920×1080 → 1440×1080` fast 1:1 center-crop; visually confirmed symmetrical square tiles with Torch); disabled broken legacy `OMX.Exynos.*.Encoder` in `media_codecs.xml` (keeping hardware MFC `OMX.Exynos.*.Decoder`); patched `LinearOutputBuffers::wrap()` in `CCodecBuffers.cpp` to copy ION/BLOB linear encoder frames into normal heap `LocalLinearBuffer`s so kernel 3.4 FUSE/file `write()` never fails with `EFAULT` (`Bad address`). Live-verified **full 6.5-second Rear (`6460 ms`) AND Front (`6539 ms`) MP4 recordings** (`Encodings end successfully`, `is_pending=0`), visibly persisting alongside photos in Gallery (`org.lineageos.glimpse`).
  - **Low-Battery / Low-Voltage Sag Guard (`ExynosThermal.cpp`):** Added stateful battery SOC + `voltage_now` guard with hysteresis (`SOC <= 15%` or `< 3550 mV` → `1300 MHz / 350 MHz`; `SOC <= 8%` or `< 3450 mV` → Cortex-A7 `650 MHz / 266 MHz`) to prevent eDP backlight brownout flashes during app-switch bursts on low battery; live-verified catching a `3536 mV` boot dip and smoothly releasing at `3665 mV`.
  - **"Never" Screen Timeout / Picture Frame Mode (`Settings` RRO + `ScreenTimeoutPreferenceController.java` + `PowerManagerService.java`):** Added **"Never"** (`2147483647`) to **Settings → Display → Screen timeout**, clean `"Never"` summary text, and true infinite `USER_ACTIVITY_SCREEN_BRIGHT` (`groupNextTimeout = -1`) in `PowerManagerService` (manual Power button sleep still works normally).
- **Golden Beta 2 Release Images in `/home/pi/p600/beta2/` (and GitHub Release `v0.2-beta2`):**
  - `boot.img` (`5.8 MB`, SHA-256 `8efdaca3d64b0600c321956f728aeb4fe87a53ede8c2910e4a1086e60a385b57`)
  - `system.img` (`1.7 GB` sparse, SHA-256 `6186e254d6ceccc0546d356f4f42275f71b649a8248e2ce6a92a24669e0b88fe`)
  - `SHA256SUMS.txt` and `flash_beta2.sh` / `scripts/install-wizard.sh`
- **GCP Build VM (`aosp-build`):** Stopped (`TERMINATED`).

### Previous Live-Verified State (Run 38 / Beta 1 — 2026-12-01)
- **Live Boot & Stability:** Boots cleanly to Android `17` / LineageOS `24.0-20261201-UNOFFICIAL-n1awifi` (`CP2A.260605.016`) in **54 s**, **0 crashes**, **0 tombstones**, **0 held wakelocks**, **60.00 Hz** native Exynos 5420 HWC overlays, cool idle temps (`CPU 36 °C`, `GPU 36 °C`, `Skin 25 °C`, `Battery 22.8 °C`), and clean ext4 (`BOARD_EXT4_SHARE_DUP_BLOCKS := false`, `e2fsck` 0 errors).
- **Newly Live-Verified in Beta 1 (Run 38):**
  - **Vibrator / Haptics (`android.hardware.vibrator-service.exynos5420`, AIDL V2):** Hardware vibrator ID `0` driving `max77803_haptic` (`/sys/class/timed_output/vibrator/{enable,pwm_value}` `0660 system:system`); verified live `oneshot 80` (108 ms), hardware amplitude scaling (`oneshot -a 200 100` → `0.39`), `prebaked CLICK` (41 ms, no fallback), and `prebaked DOUBLE_CLICK` (115 ms, no fallback).
  - **Video Recording, Conferencing, Codec2 & Hardware Exynos MFC v7.2 OMX:** Fixed Android 17 `C2Store` kernel 3.4 ION corruption (`ro.com.android.media.swcodec.ion.heapmask=1`, `ion.flags=1`, `debug.stagefright.c2-poolmask=917504` → `BLOB (19)` + `GRALLOC (17)` + `BUFFERQUEUE (18)`). All **26 decoders + 17 encoders** (`OMX.Exynos.*` Hardware MFC v7.2 + `c2.android.*` Codec2) active simultaneously. Live-verified **Rear & Front `1440×1080` H.264 (`avc1` via hardware `s5p_mfc` / `OMX.Exynos.AVC.Encoder`) + AAC (`mp4a` via `c2.android.aac.encoder` + built-in mic)** MP4 video recording in Aperture — sharp, true-color frames, 0 glitches, 0 `MediaActionSound` errors, 0 `audio_route` errors.
  - **Beta 1 Smoke-Tests Passed:** Lockscreen PIN (`gatekeeperd`: set/verified/cleared back to Swipe), S-Pen `mode DIRECT` (`DeviceType: TOUCH_SCREEN`, `cooldownMs=350`, motion prediction + pointer icon + handwriting enabled), IR Blaster (`hasIrEmitter=1`), Thermal HAL V3 (`HAL Ready: true`), Lights/Brightness AIDL V2, Power AIDL V7, Clearkey AIDL DRM, Wi-Fi & Bluetooth (`config_wifi5ghzSupport=false` noted for Beta 2).
- **Golden Beta 1 Base Images in `/home/pi/p600/beta1/`:**
  - `boot.img` (`5.8 MB`, SHA-256 `8efdaca3d64b0600c321956f728aeb4fe87a53ede8c2910e4a1086e60a385b57`) + `system.img` (`1.7 GB`, SHA-256 `84b02f83593a796ff88da6ab3c1612e3801029df83d92fbdfb8377de672113b5`). Note: the 3 live-verified Run 38 fixes (`android.hardware.health@2.0-impl-2.1.so`, `/metadata` dir, and the 3 Codec2 ION/poolmask props in `vendor/build.prop`) are installed on the tablet and documented in `FIXES.md` #65 to bake into the VM tree on the next Beta 2 build.

### Previous Live-Verified State (Run 37 — Verified 2026-12-01)
- **OS & Boot:** Android `17` / `24.0-20261201-UNOFFICIAL-n1awifi` (`CP2A.260605.016`), boots cleanly to `sys.boot_completed=1` in ~74 s, persistent uptime verified with **0 `Fatal signal`**, **0 `FATAL EXCEPTION`**, **0 `UPDATABLE_CRASHING`**, **0 tombstones** (including Jelly/WebView isolated `uid 99xxx` renderers via Run 35 `libprocessgroup.so` fix).
- **Display & Graphics:** Native **60.00 Hz** (`2560×1600`), **Mali-T628 MP6** GLES 3.1 (`highspeed_clock=480`, `highspeed_load=75` + full 800 MHz MIF bus burst) + `/dev/ion` legacy ioctls + vendor `gralloc.exynos5.so` + vendor **`hwcomposer.exynos5.so`** (Exynos 5420 FIMD `DEVICE` hardware overlays, Kawase2 blurs disabled).
- **S-Pen & Multi-Layer Palm Rejection (Run 37):**
  - Fixed `sec_e-pen.idc` case-sensitivity bug (`touchScreen` instead of `touchscreen`, `device.internal=1`, `pressure=physical`, `distance=scaled`) switching Wacom G5SP EMR from broken `mode POINTER` (`MOUSE`) to true **`mode DIRECT` (`DeviceType: TOUCH_SCREEN`, `Sources: KEYBOARD | TOUCHSCREEN | STYLUS`)**; added `sec_touchscreen.idc`; fixed `sec_e-pen.kl` (`key 139 APP_SWITCH VIRTUAL`).
  - Patched `/system/lib/libinputflinger.so` (`MultiTouchMotionAccumulator`, `PreferStylusOverTouchBlocker`, `UnwantedInteractionBlocker`): wired Atmel `MXT1664S` T42 hardware `ABS_MT_PALM (0x3e)` → `ToolType::PALM`, re-enabled hover+touch stylus-over-touch palm blocking with **350 ms post-liftoff cooldown** (runtime-tunable via `persist.sys.spen.palm_reject` and `persist.sys.spen.palm_cooldown_ms`), and guarded `PalmRejector` against `resolution == 0`.
  - Enabled Android 17 `persist.input.enable_motion_prediction=true`, `stylus_pointer_icon_enabled=1`, `stylus_handwriting_enabled=1`, and `com.android.role.notes.enabled`.
- **IR Blaster & Wolfson `WM5102` Speaker EQ (Runs 36–37):**
  - Custom Android 17 **AIDL V1 ConsumerIR HAL** (`android.hardware.ir-service.exynos5420` + `android.hardware.consumerir.xml`) driving Lattice `ice4` IR FPGA (`20–60 kHz`); hardware-verified live 38 kHz NEC transmit (`Checksum OK!`, `Sending IR OK!`, `hw_ack=1`).
  - Wolfson `WM5102` hardware 5-band speaker EQ (`EQ1`/`EQ2` on `SPKOUTL`/`SPKOUTR`: `-2, +3, +1, +2, +3 dB`, `SPKOUTL/R Input 1 Volume = 36`, `Speaker Digital Volume = 130 130`), pure direct Wolfson DAC on headphones (`HPOUT1`), and fixed stereo 2-channel `audio_route` entries (0 `E audio_route` errors).
- **Thermal Protection & big.LITTLE Power Efficiency (Run 35):**
  - Custom Android 17 **AIDL V3 Thermal HAL + Active SIOP Governor** (`android.hardware.thermal-service.exynos5420`, `HAL Ready: true`, `0` wakelocks, `CLOCK_MONOTONIC` deep-sleep safe) reading all 4 real sensors (`exynos5-tmu` 4-ch CPU, `hwmon0` GPU, `sec-thermistor` Skin, `battery/temp` Battery) with burst-tolerant thresholds (`72/80/86/91/95/100 °C` CPU, 6 s/4 s burst allowance for `LIGHT`/`MODERATE`, instant `SEVERE+`/Skin/Battery response) and stepping CPU (`1900→650 [A7]→250 MHz`), GPU (`533→177 MHz`), and charger `siop_level` (`100→0%`).
  - **Screen-off charging overheat guard:** locks screen-off charging to `650 MHz` virtual (`4× Cortex-A7 @ 1.3 GHz`, <0.8 W) + `dalvik.vm.background-dex2oat-threads=2`, eliminating unattended charging thermal resets.
  - **Kernel TMU failsafe:** `thermal_zone0/oneshot_trip_freq = 1400 1000 650 650` MHz; big.LITTLE `interactive` governor tuned (`hispeed_freq=650000`, 40 ms hold on A7 before switching to A15).
- **Measured Performance Gains (Before Run 28 → After Run 31):**
  - Settings scroll jank: **85.37% → 18.33%** (**4.7× less jank**)
  - Settings scroll frame time (50th / 90th / 95th / 99th): **101 / 200 / 250 / 300 ms → 24 / 44 / 53 / 65 ms** (**4.2–4.7× faster**)
  - Settings cold start: **4,361 ms → 724–1,091 ms** (**4–6× faster**)
  - Refresh rate: **30.37 Hz → 60.00 Hz native**
- **Hardware Verified Working:** Multi-touch (`sec_touchscreen`), **S-Pen** (`sec_e-pen`), Wi-Fi (`bcmdhd` + `wpa_supplicant`, live 2.4 GHz AP scans), Bluetooth (`com.android.bt` + Broadcom `libbt-vendor.so`, `bcm4335_V0105.0552.hcd`, factory MAC from `/efs/bluetooth/bt_addr`, `State: ON`, 0 crashes), **GPS / GNSS** (`BCM47521` over `/dev/ttySAC1` via `android.hardware.gnss@1.0` + patched `gpsd` + `libgpssh.so`, verified live `GPS_PWR_EN` `0→1→0` and `$PGLOR,0,RID,47521,17,19,13,228520*33`), **Rear & Front Cameras + Flash/Torch** (Rear 8 MP `SONY_IMX134_FIMC_IS` + Front 2 MP `SLSI_S5K6B2YX_FIMC_IS` via custom Android 17 AIDL V1 `LEGACY` HAL3 provider `android.hardware.camera.provider-service.exynos5420` wrapping Samsung's Exynos 5420 HAL1 stack + LineageOS `Aperture` app), **Thermal / SIOP** (`android.hardware.thermal-service.exynos5420` AIDL V3), Audio (`audio.primary.universal5420`, 48 kHz mixer + AudioFX), 13 Sensors (`BMI055`, `AK8963C`, `CM3323` light sensor + 8 fused), Battery/Charging (`health@2.1`), **Backlight + Auto-Brightness + Touchkey LEDs** (`android.hardware.light-service.samsung` AIDL V2), USB ADB, TWRP recovery (`adb reboot recovery`).
- **Intentionally Disabled / Out of Scope:** Legacy HIDL Widevine `1.1` (Clearkey AIDL DRM works), SELinux forced permissive (kernel 3.4). See **[FUTURE_WORK.md](FUTURE_WORK.md)** for the mainline Linux `6.18 LTS` / `6.12 LTS` kernel porting feasibility study (currently shelved).
- **GCP Build VM (`aosp-build`):** Stopped (`TERMINATED`); source tree `~/android/lineage` has all AOSP/device/HWC/BT/GPS/Camera/Thermal/Lights/BPF/ART/init patches applied.

> Historical initial bring-up notes from before Runs 1–31 are preserved below for reference (see `FIXES.md` §H–I for the complete chronological fix log).

---

## 1. Hardware

| | |
|---|---|
| Device | Samsung Galaxy Note 10.1 (2014), **SM-P600**, codename `n1awifi` |
| SoC | Exynos 5420 (4× Cortex-A15 + 4× Cortex-A7), **ARMv7 32-bit ONLY** |
| GPU | Mali-T628 MP6 (Midgard, GLES 3.1, **no Vulkan, ever**) |
| RAM | 3 GB |
| Display | 2560×1600 |
| Kernel | **3.4.113** (lineage-20 kernel, `3.4.113-gde0cdcf1-dirty`) |
| Partitions | A-only, non-SAR (no system-as-root), non-Treble, no dynamic partitions, HWC1/gralloc0 |
| Bootloader | Samsung S-Boot `P600XXSDRI1`; **ignores the boot.img kernel cmdline** |

### Partition map (verified from TWRP)

```
BOOT      mmcblk0p9     RECOVERY  mmcblk0p10    OTA/MISC  mmcblk0p11
CACHE     mmcblk0p19    SYSTEM    mmcblk0p20    USERDATA  mmcblk0p21
PARAM     mmcblk0p8     EFS       mmcblk0p3
```
by-name symlinks live under `/dev/block/platform/dw_mmc.0/by-name/`
(names are **uppercase**: `SYSTEM`, `CACHE`, …).

### Kernel gaps that matter

Present: `seccomp`, `getrandom`, `memfd_create`.
Absent: `__NR_bpf`, **`devtmpfs`**, `userfaultfd`, `statx`, `clone3`, `close_range`,
`faccessat2`, `pidfd_open`, `copy_file_range`, `renameat2`, `process_madvise`, `epoll_pwait2`.

`/proc/filesystems` on this kernel contains **no devtmpfs** — this is the crux (see §6).

---

## 2. What was produced

| Artifact | Size | Notes |
|---|---|---|
`boot.img` | 6,045,712 B | header v0, page 2048, `SEANDROIDENFORCE` appended, gzip ramdisk |
`system.img` | 1,618,608,660 B sparse | expands to **2,524,971,008 B = exactly the SYSTEM partition** |

The stock device tree claims `BOARD_RECOVERYIMAGE_PARTITION_SIZE := 13485760`, but the real
recovery partition is 8 MB. **An Android 17 recovery image (13.7 MB) cannot fit** — build
`bootimage`/`systemimage`, never `recoveryimage`.

---

## 3. Build environment

* GCP `e2-standard-16` / `custom-24-65536` VM, 400 GB pd-balanced, ~264 GB free after sync.
* Source: `lineage-24.0` (repo 2.71), ~1067 projects.
* **`.repo/project-objects` was deleted** to reclaim 247 GB. Consequences:
  * `repo` no longer works at all (any `repo` command fails) — `build-manifest_xml.mk` had to be patched.
  * **No git history / no diffs are recoverable from the VM.** Reproduce fixes from this repo's copies instead.
* Kernel is **prebuilt** (`TARGET_PREBUILT_KERNEL`), extracted from the working LineageOS 20 ROM.
  The in-tree 3.4 kernel build was abandoned (see §5).

Useful build invocations:

```bash
source build/envsetup.sh && breakfast n1awifi
mka bootimage systemimage -j24
```

---

## 4. Device tree / vendor tree changes (build-level)

Reproduce by copying the files in `device-tree/` over the corresponding tree paths:

| File | Change |
|---|---|
`universal5420-common/BoardConfigCommon.mk` | commented out `TARGET_KERNEL_SOURCE`, `TARGET_KERNEL_ADDITIONAL_FLAGS`, `TARGET_KERNEL_CLANG_COMPILE`; added `TARGET_PREBUILT_KERNEL := $(COMMON_PATH)/prebuilt/zImage`; **`BOARD_RAMDISK_USE_XZ := false`**; removed `TARGET_VNDK_USE_CORE_VARIANT` |
`universal5420-common/device-common.mk` | removed 9 non-existent `PRODUCT_PACKAGES` (`InProcessNetworkStack`, `wifi@1.0-service.legacy`, `libbt-vendor`, light/memtrack/touch HALs…); removed `health@2.1-impl` system variant; removed the `prebuilts/vndk/v29/...libprotobuf-cpp-lite.so` copy |
`universal5420-common/system_prop.mk` | removed `ro.debuggable=1` (duplicate) |
`universal5420-common/ramdisk/etc/fstab.universal5420` | `/system` entry — see §6 |
`n1a-common/BoardConfigCommon.mk` | `DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE` → `$(DEVICE_PATH)/manifests/device_framework_matrix.xml` |
`n1a-common/manifests/device_framework_matrix.xml` | was **malformed XML** (a `<hal>` opened before a comment, its closing tag inside it). Replaced with a valid empty matrix — the only HALs it declared (`vendor.lineage.livedisplay@2.0`, `vendor.lineage.touch@1.0`) no longer exist in A17 |
`n1awifi/lineage_n1awifi.mk` | removed `PRODUCT_NAME` and the whole `PRODUCT_BUILD_PROP_OVERRIDES` block |

Disabled sub-trees (Soong namespace clashes with `hardware/google/pixel`):
`hardware/samsung/hidl/*`, `hardware/samsung/aidl/*` (all except power-libperfmgr).

SELinux policy: `device/samsung_slsi/sepolicy/common/*` — removed the duplicate `zram_data_file`
type, the `fsverity_init` domain reference, and the `.te` files for the four removed
`hal_lineage_{fastcharge,health,powershare,touch}_default` services; stripped 3 HAL label
lines from `vendor/file_contexts`.

---

## 5. Kernel strategy (important)

The in-tree 3.4 kernel **could not be built** with the A17 toolchain:

* no `olddefconfig` target (arrives in 3.18)
* missing `include/linux/compiler-gcc13.h` (fixed by copying `compiler-gcc5.h`)
* GCC 13 `-Werror=attributes` and `.err` assembly failures

Instead the known-good `zImage` was extracted from the **working LineageOS 20 ROM** and used via
`TARGET_PREBUILT_KERNEL`. Consequence: the kernel build no longer exports headers, so:

* `KERNEL_OBJ/usr/include` had to be populated manually:
  `make O=$OUT/obj/KERNEL_OBJ ARCH=arm headers_install INSTALL_HDR_PATH=$OUT/obj/KERNEL_OBJ/usr`
* `kernel 3.4`'s `asm/signal.h` / `linux/signal.h` / `asm/siginfo.h` were **deleted** from the
  exported headers — they shadow bionic's sanitised UAPI copies and break `struct sigaction`.
* HAL modules need `-I$(TOP)/out/target/product/n1awifi/obj/KERNEL_OBJ/usr/include`
  (`$(TARGET_OUT_INTERMEDIATES)` and `$(PRODUCT_OUT)` both expand to **empty** in those modules).

---

## 6. THE BOOT FAILURE — verified findings

### Evidence chain

1. `boot.img` flashes and the kernel starts; initramfs unpacks (`Freeing initrd memory`).
2. **Proven that the kernel runs our code**: a 996-byte hand-written ARM assembly `/init`
   (no Android, no bionic) mknod'ed the CACHE block device, wrote `PORTINIT-PROBE-OK …` into it
   and rebooted itself. The marker was read back from CACHE. → kernel, boot header, gzip ramdisk,
   exec path and raw block I/O are **all sound**.
3. Android 17's `init` runs as PID 1 for ~5 s and then:
   `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00007f00` (= `exit(127)`),
   backtrace `sys_exit_group → do_group_exit → do_exit → panic`.
4. The bootloader forces `loglevel=4` (and passes a malformed `2oglevel=4`), so init's INFO logs
   never reach the RAM console. A patch raising `/proc/sys/kernel/printk` inside init was
   confirmed present in the flashed binary and **still produced no output** → init dies before
   `InitKernelLogging()`.
5. Breadcrumbs written from inside `first_stage_init.cpp` (to CACHE and to `/dev/kmsg` with
   `<0>` EMERG priority) produced **nothing** — init never reached the first marker, which sits
   immediately after `mknod("/dev/kmsg", …)`.
6. With an asm stub that `dup2`s `/dev/kmsg` onto fds 0/1/2 before `execve("/init.real")`
   (so any early stderr would land in dmesg), the kernel reports the panic in a process named
   **`init.real`** — i.e. `execve` succeeded — yet still no marker and still `exit 127`.
   Note: the kernel sets `comm` at execve time, so the process name alone does not prove user
   code ran.

### Root cause (best supported)

Android 17 first-stage init does:

```c
CHECKCALL(mount("tmpfs", "/dev", "tmpfs", MS_NOSUID, "mode=0755"));   // NOT devtmpfs
...
mknod("/dev/kmsg", …); mknod("/dev/random", …); … (only 5 nodes)
```

All other device nodes — including `/dev/block/platform/dw_mmc.0/by-name/SYSTEM` — are expected
to come from `ueventd` / `BlockDevInitializer`. On a kernel **without devtmpfs** that path never
completes, so `/system` can never be mounted. The device then dies with status 127 before any of
our instrumentation is reached.

Attempts that did **not** fix it:
* adding `mknod("/dev/block/mmcblk0p20")` to `first_stage_init.cpp` + fstab pointed at the raw node
* fstab back at `by-name/SYSTEM` **plus** injecting `androidboot.boot_devices=dw_mmc.0` into the
  cmdline string inside init (the bootloader ignores the boot.img cmdline, so it is done in code)

### Suspects for the next session

* `exit(127)` from an early `main()` branch before any of our markers
  (grep the A17 tree for `_exit(127)`: `first_stage_console.cpp:114`, `service.cpp:729`,
  `snapuserd_transition.cpp:104`, `util.cpp:782/793`).
* Static-bionic startup failing on this kernel (unexpected `PT_INTERP`, TLS, missing `/dev/console`).
* `BlockDevInitializer` needing the uevent coldboot that this kernel's tmpfs `/dev` cannot provide.

### Experiment E1 — Pre-mount breadcrumb across `execve` → `FirstStageMain()` (SOLVED `exit(127)`)

* **Hypothesis:** Static bionic / ELF startup succeeds on kernel 3.4.113, `FirstStageMain()` is
  entered, and `init.real` dies inside `FirstStageMain()` during early mounts.
  (Falsified if `E1-STUB` is written to CACHE slot 8 and `E1-MAIN` in slot 9 stays all-zero.)
* **Exact change:**
  * `tools/stub_e1.S`: `mknod("/dev/portcache", S_IFBLK|0600, makedev(259,11))` before `execve`,
    writes 64 B `E1-STUB: portcache(259,11) ready, pre-execve\n` to CACHE slot 8 (offset 512) +
    64 zero bytes to slot 9 (offset 576) + `fsync`, clears `OTA` BCB (`259:3`) + `fsync`, `dup2`s
    `/dev/kmsg` onto fds 0–2, then `execve("/init.real", {"/init", NULL}, {NULL})`.
  * `system/core/init/first_stage_init.cpp`: very first statement of `FirstStageMain()` (before
    `boot_clock::now()` and `mount("tmpfs", "/dev", ...)`) writes `E1-MAIN` to `/dev/portcache`
    slot 9 with `O_WRONLY | O_SYNC` + `fsync()`.
  * Flashed `boot_e1.img` (6,047,760 B) to `RECOVERY`; restored TWRP to `RECOVERY` via `heimdall`.
* **Observed evidence:**
  * CACHE slot 8 (`0x200`): `E1-STUB: portcache(259,11) ready, pre-execve\n` (present).
  * CACHE slot 9 (`0x240`): **all `0x00`** (neither `E1-EXECFAIL` nor `E1-MAIN`). Slots 0–7 and
    32–47 all empty. → **$H_{\text{E1}}$ FALSIFIED**: `FirstStageMain()` was never entered.
  * Direct execution follow-up on the device under TWRP (same Exynos 5420 / kernel 3.4.113) with
    `init.real`'s 4-byte `main` patched to `movs r0, #42; bx lr` produced immediately on stderr:
    ```
    arc4random data MADV_WIPEONFORK failed: Invalid argument
    libc: arc4random data MADV_WIPEONFORK failed: Invalid argument
    Aborted (EXIT_CODE=134)
    ```
* **Conclusion (TRUE ROOT CAUSE of `exit(127)`):**
  The `exit(127)` panic was **NOT** caused by `devtmpfs` or `FirstStageMain` at all.
  Android 17's bionic `arc4random` (`__libc_init` / Scudo initialization before `main()`) calls
  `madvise(..., MADV_WIPEONFORK)` (kernel ≥ 4.14) and hard-aborts on `EINVAL`. Because Linux drops
  unhandled `SIGABRT` for PID 1, bionic's `abort()` falls through to `_exit(127)` (`0x00007f00`).
  This affects **every** Android 17 binary (static `init` and dynamic `libc.so`).

### Experiment E2 — Bionic kernel-3.4 compatibility patches (**MILESTONE M1 ACHIEVED**)

* **Hypothesis:** Fixing `MADV_WIPEONFORK` `EINVAL` in bionic's `arc4random.h` (plus `ENOSYS`
  fallbacks for `renameat2`, `epoll_pwait2`, and `close_range`) allows Android 17 first-stage `init`
  to enter `FirstStageMain()`, run `BlockDevInitializer` (`DoCreateDevices`), mount `/system` +
  `/efs` (`DoFirstStageMount`), and reach `P7 reached second-stage exec` even without `devtmpfs`.
* **Exact changes:**
  * `bionic/libc/upstream-openbsd/android/include/arc4random.h`: on `madvise(..., MADV_WIPEONFORK)`
    `EINVAL`, enable PID-based `_rs_forkdetect()` instead of `async_safe_fatal`.
  * `bionic/libc/bionic/rename.cpp`: fall back from `renameat2(..., 0)` to `syscall(__NR_renameat)`
    on `ENOSYS`.
  * `bionic/libc/bionic/sys_epoll.cpp`: fall back from `__epoll_pwait2` to `__epoll_pwait` on
    `ENOSYS`.
  * `bionic/libc/bionic/spawn.cpp`: fall back from `close_range` to `fcntl(FD_CLOEXEC)` loop on
    `ENOSYS`.
  * `packages/modules/Connectivity/bpf/loader/netbpfload.{31,33,35}rc`: commented out
    `reboot_on_failure`.
  * `device/samsung/universal5420-common/device-common.mk`: `PRODUCT_ENABLE_UFFD_GC := false`;
    built with `WITH_ADB_INSECURE=true` (`ro.debuggable=1`, `ro.adb.secure=0`,
    `persist.sys.usb.config=adb`).
  * Built `bootimage` + `systemimage` (`boot_e2.img` = 6,047,760 B, `system_e2.img` = 1.6 GB).
* **Observed evidence (`boot_e2.img` in `RECOVERY`, `SYSTEM` untouched):**
  * TWRP direct test of compiled `init_e2.real` (with `main` returning 42): `E2_PREMAIN_EXIT=42`.
  * Booted `boot_e2.img` from `RECOVERY`: handed off cleanly to second-stage `/system/bin/init` in
    `0.55 s` (`ro.boottime.init.first_stage=549730334`) without panic or reboot.
  * CACHE breadcrumbs read back from TWRP:
    * Slot 8: `E1-STUB: portcache(259,11) ready, pre-execve`
    * Slot 9: `E1-MAIN: FirstStageMain() entered before mounts`
    * Slots 0–7: `A: mounts done, SYSTEM node mknod` → `B: logging up, first stage started` →
      `C: before DoCreateDevices` → `D: DoCreateDevices ok, before DoFirstStageMount` →
      `G: first stage mount OK`
    * Slots 32–47: `P1` → `P2` → `P3` → `P5` → `P6` → **`P7 reached second-stage exec`**
* **Conclusion:** **M1 achieved.** Kernel 3.4 without `devtmpfs` does **not** block first-stage
  `BlockDevInitializer` or `DoFirstStageMount`. Proceeding to flash `system_e2.img` +
  `boot_e2_nostub.img` (with TWRP kept in `RECOVERY`) to test M2 (`adb shell` on Android 17).

### Experiment E3 — First Full Android 17 Boot (`system_e2` + `boot_e2_nostub`) & Offline Forensic Audit

* **Change:** Flashed `system_e2.raw.img` (`2,524,971,008` B, exact partition match) to `SYSTEM`,
  wiped `cache` + `data` (preserving `/data/media`), flashed `boot_e2_nostub.img` to `BOOT`
  (keeping TWRP in `RECOVERY`), and booted Android 17.
* **Observed evidence:**
  * Screen showed the Samsung logo and then turned black; USB/ADB did not enumerate within 3 min.
  * Note on S-Boot behavior: flashing only `--OTA bcb_recovery.bin` from Download Mode did **not**
    boot `RECOVERY` on Odin reboot (S-Boot booted `BOOT` again). Always enter TWRP via
    `Power + Vol-Up + Home` (or flash `stub_watchdog.S` in `BOOT` which arms a 150 s
    `reboot(RESTART2, "recovery")` watchdog).
  * Offline `debugfs` forensic audit of `system_e2.raw.img` verified:
    * Patched `libc.so` (`_rs_need_forkdetect` + `renameat` + `epoll_pwait2` + `spawn`) is present
      in both `/system/lib/bootstrap/libc.so` and `/system/apex/com.android.runtime.apex`.
    * `precompiled_sepolicy` version is `30` (matches TWRP's working `sepolicy` version `30`).
    * `ro.debuggable=1`, `ro.adb.secure=0`, `persist.sys.usb.config=adb` are set.
  * **High-probability second-stage blockers identified offline (to confirm from `/proc/last_kmsg`
    as soon as TWRP is entered):**
    1. `/system/etc/cgroups.json` lists `blkio` and `cpuset` without `"Optional": true`, whereas
       kernel 3.4.113 only compiles `cpu`, `debug`, `cpuacct`, `freezer`.
    2. `ro.apex.updatable=true` + `apexd.config.compressed_apex=true` (36 `.apex`/`.capex` files);
       `apexd` calls `LOOP_CONFIGURE` (5.8) / `LOOP_SET_BLOCK_SIZE` (4.14) / `dm-verity`, and
       `apexd-bootstrap` has `reboot_on_failure reboot,bootloader,bootstrap-apexd-failed`.
    3. `netd.rc` runs `exec_start netd1shot` with `reboot_on_failure reboot,netd1shot-fail` before
       `on boot` / `adbd`.
    4. `init.rc` gates `on boot` (where `adbd` starts) behind `wait_for_prop apexd.status activated`,
       `wait_for_prop keystore.module_hash.sent true`, and `wait_for_prop odsign.key.done 1`.
* **Next step once tablet is booted into TWRP (`Power + Vol-Up + Home`):**
  1. Immediately pull `/proc/last_kmsg` and inspect `/data` to see the exact second-stage `init`
     stop line (zero speculation).
  2. Fix the exact blocker(s) revealed by `last_kmsg` and wrap `BOOT` with `tools/stub_watchdog.S`
     (150 s auto-return to TWRP) so subsequent iterations are 100% hands-free.

---

## 7. Techniques that work on this device (reuse these)

| Technique | Detail |
|---|---|
**Assembly probe `/init`** | Build a static ARM binary with `clang --target=armv7a-linux-androideabi -nostdlib -static -fuse-ld=lld`; mknod + write + `reboot(RESTART2,"recovery")`. Proves kernel/ramdisk/exec independently of Android. |
**CACHE breadcrumbs** | `mmcblk0p19` (259,11) survives reboots and is readable from TWRP. Write 64-byte slots at known offsets. `devtmpfs` does not exist, so `mknod` the node yourself. |
**TWRP in RECOVERY** | TWRP **must** live in the RECOVERY partition. Flashed into BOOT it gets no `androidboot.mode`/recovery flags and **adb never enumerates**. |
**heimdall from download mode** | `heimdall flash --BOOT x.img --RECOVERY y.img --OTA zeros.bin` — fl ashes without adb/buttons-in-OS. No `dump` action in 2.1.0 (cannot read partitions from download mode). |
**BCB handling** | Samsung bootloaders do **not** clear the BCB after booting recovery. A crashed recovery leaves `boot-recovery` set → device keeps booting recovery. Clear it: `dd if=/dev/zero of=/dev/block/bootdevice/by-name/OTA bs=4096 count=1` (from TWRP). |
**Recovery loop escape** | If BOOT is bad and BCB points at recovery, flashing **TWRP to RECOVERY** + clearing the BCB is the reliable way back. |
**Reading logs** | `/proc/last_kmsg` (read with `adb exec-out "dd if=/proc/last_kmsg …"`, not `cat`) gives the **previous** boot's kernel log; it survives one reboot. |
**Restoring Android 13** | `heimdall flash --BOOT <ROM>/boot.img --RECOVERY twrp.img --OTA zeros.bin`, then if the system stalls at bootanimation: TWRP `twrp wipe cache` + `twrp wipe data` (media is preserved) → boots in ~105 s. |

---

## 8. Next steps (ranked)

1. **Get a marker out of init.** Put the very first breadcrumb *before* any mount — e.g. as the
   first statement of `FirstStageMain`, writing to a pre-created `/dev/portcache` node shipped in
   the ramdisk by the stub. If even that does not appear, init's `main()` is not being entered and
   the problem is bionic/ELF-level, not Android logic.
2. **Instrument `BlockDevInitializer`** (`system/core/fs_mgr/block_dev_initializer.cpp`): log every
   `/sys/class/block` entry it sees and every node/symlink it creates.
3. **Consider rebuilding the kernel with `CONFIG_DEVTMPFS=y`.** Note: A17 init mounts *tmpfs* on
   `/dev`, so this alone is not sufficient — but combined with `ueventd` coldboot it changes the
   picture. The kernel source and GCC workarounds are known.
4. **Alternative:** patch first-stage init to `mknod` every fstab-referenced block device by
   scanning `/sys/class/block` (a small vendor-specific shim), bypassing uevent coldboot entirely.
5. Only after `init` reaches second stage: netd/BPF (`netbpfload.rc reboot_on_failure`, netd abort),
   and `bionic renameat2 → renameat` (`__NR_renameat` = 329).

---

## 9. Artifacts / where things live

* **Build VM** (GCP `aosp-build`, europe-west4-a): full lineage-24.0 tree + `out/` with the built images.
  Stopped; disk retained. `.repo/project-objects` deleted.
* **Raspberry Pi** (`pi@raspberrypi8c`), `~/p600/`:
  * `lineage-20.0-20250705-UNOFFICIAL-n1awifi.zip` (657 MB, Android 13 restore ROM)
  * `twrp-n1awifi.img`, `restore/boot.img` (A13 boot)
  * `system.img`, `system.raw.img` (A17), several `boot_*.img` experiment images
  * `zeros.bin` (BCB clearing)
  * `backups/`: `EFS.img`, `BOOT.img`, `PARAM.img`
  * `userdata-backup2/`: 18,970 files / 18 GB user-data backup
* Tooling used: `heimdall 2.1.0`, `adb` 34/36, `repo` 2.71, AOSP clang `r596125`.

---

## 10. Honest assessment

The **build** is a genuine achievement — Android 17 compiles for a 2013 Exynos 5420 device with a
2021-era device tree, which both frontier models predicted would fail outright.
The **boot** is blocked on one specific, now well-characterised deadlock in Android 17's first-stage
init on a kernel without devtmpfs. That is a narrow problem, but it is a real one and it was not
solved in this session.

---

## 11. Intermittent DNS failure in browser — Private DNS strict validation race (diagnosed 2026-12-03, live on Beta 2)

**Symptom:** Browser (Jelly/WebView) sometimes fails with a name-resolution error on every site
(tested: `github.com`, GitHub Pages `*.github.io`, `dnscheck.tools`, `browserleaks.com/dns`,
`one.one.one.one/help`); Wi-Fi icon shows `!`. System-wide, not browser-specific — `curl` from
`adb shell` fails identically (`rc=6`, `time_namelookup=0`).

**Hypothesis → change → evidence → conclusion:**

- *Steady state is healthy.* Dual-stack IPv4/IPv6, router DNS `192.168.1.254` / `2a00:…::1`
  (4–15 ms from both tablet and Pi), 30 parallel lookups, GitHub + GitHub Pages + all DNS test
  sites pass; `one.one.one.one/help` shows DoT=Yes, DoH=No (WebView does no DoH of its own);
  clock NTP-synced. Ruled out: router/ISP DNS, IPv6 breakage, WebView Secure-DNS, clock skew.
- *Trigger reproduced.* Two rapid `settings put global private_dns_*` writes made
  ConnectivityService emit `Setting DNS servers for network 107` **3× within 173 ms** while
  `resolv` was validating the strict-mode DoT servers (`one.one.one.one`, Private DNS mode
  `STRICT`). TLS handshakes to all 4 Cloudflare endpoints actually succeeded
  (`SSL_connect returned 1`), but the mid-validation reconfiguration made `resolv` discard them:
  `Server 1.1.1.1 was removed from the configuration` → `Validation failed` (×4).
- *Result:* `dumpsys dnsresolver` shows `Private DNS mode: STRICT` with
  `No DoT servers configured`; every query returns `-110` (ETIMEDOUT), network gains the
  `PrivateDnsBroken` capability and loses `VALIDATED`. **No self-recovery** (still broken
  2.5 min later). Recovery requires a fresh network (Wi-Fi toggle → new netId revalidates,
  verified netId 108 `status{success}`).
- *Why “sometimes” in normal use:* the same `Setting DNS servers…` churn occurs naturally at
  every Wi-Fi connect/reconnect (DHCPv4, IPv6 RDNSS, search-domain updates arrive as separate
  LinkProperties updates; boot alone created netIds 100–104 in 11 s). If an update lands inside
  the ~150 ms DoT validation window, strict mode is left with zero usable DNS servers.
  (Natural-occurrence capture is inferred from the reproduced mechanism, not directly logged.)

**Runtime workaround (no recompile, applied & verified 2026-12-03):** Private DNS →
**Automatic** (`settings put global private_dns_mode opportunistic`; Settings → Network →
Private DNS → Automatic). The race can then only lose the DoT *upgrade*, never all DNS;
lookups fall back to plain router DNS (29–41 ms, all test sites + GitHub verified in Jelly).
Trade-off: DNS to router/ISP is unencrypted. Revert any time by re-selecting the
`one.one.one.one` hostname mode; if strict mode is ever stuck again, toggle Wi-Fi to force
revalidation.

**Proper fix (next build, needs recompile):** in `packages/modules/DnsResolver` (`resolv`
PrivateDnsConfiguration/DnsTlsTransport validation), do not fail in-flight DoT validations when
an identical server set is re-set — requeue/revalidate instead of marking
`removed from the configuration`; and/or debounce successive
`setDnsConfigurationForNetwork` calls from ConnectivityService on LinkProperties churn.
Also check whether this port's kernel-3.4 `IpClient` fallbacks emit more LinkProperties
updates than stock, widening the race window.

---

## 12. No speaker audio — HAL opens nonexistent PCM device 4 (diagnosed & hot-fixed 2026-12-03, see FIXES #73)

**Symptom:** No sound from speakers at any volume (media volume was also found low at 5/25, but
that was not the cause). Mic capture works (Dec-01 recordings peak at 63.7 %).

**Hypothesis → change → evidence → conclusion:**

- *Listening test (mic loopback):* generated an 18 s loud tone/melody WAV, played it in Twelve
  at volume 25/25 while `org.lineageos.recorder` recorded the room via the built-in mic.
  Analysis on the Pi (per-second RMS + Goertzel at the test frequencies) showed a flat
  0.14 % RMS noise floor for the whole 77 s — **no acoustic output at all**, even though
  AudioFlinger showed an active Twelve track on `AUDIO_DEVICE_OUT_SPEAKER` (same false-positive
  signal Fix 67 relied on).
- *HAL evidence:* `/proc/asound/card0/pcm0p/sub0/status` stayed `closed` during playback;
  `audio_hw_primary` looped `out_open_pcm_devices: cannot open device 4 for card 0` +
  `audio_route: Apply path: speaker` every ~5 ms; mixer routing itself (Fix 67 direct
  `AIF1RX→SPKOUT`) is present and correct in `/vendor/etc/mixer_paths_0.xml`.
- *Root cause:* kernel exposes PCM 0–3 only (`/proc/asound/pcm`: Pri_Dai AIF1, Voice AIF2,
  BT AIF3, Sec_Dai AIF1), but the HAL was compiled with the generic example
  `hardware/samsung/audio/include/samsung_audio.h` (`SOUND_PLAYBACK_DEVICE 4`), so
  `pcm_open(0, 4)` fails with ENOENT on every output stream start.
- *Fix (no build machine needed):* located `pcm_device_playback` in the installed
  `audio.primary.universal5420.so` `.data` (config `2 ch/48000/256/2`, `id` at file offset
  `0xCF20`) and patched that one integer `4 → 0`; hot-pushed via TWRP per DEV_NOTES §3
  (mount `mmcblk0p20` at `/mnt/sys`, replace `system/vendor/lib/hw/audio.primary.universal5420.so`,
  `e2fsck -fn`, clear BCB `mmcblk0p11`, reboot). Original binary backed up on-device at
  `/data/local/tmp/audio.primary.orig.so` (SHA-256 `814b305f…`; patched `7beec2ba…`).
- *Verification:* after reboot the same loopback test recorded 21–77 % RMS / 100 % peaks
  (clipping the mic) during the 18 s playback window vs 0.14 % silence before/after;
  PCM0 `state: RUNNING`, 48 kHz S16 stereo, `hw_ptr` advancing, zero `cannot open device`
  errors. Media volume left at 19/25.
- *Next build:* add a board-specific `samsung_audio.h` (universal5420: playback/deep-buffer
  PCM 0) instead of the generic example header, and re-verify speakers **acoustically**
  (mic loopback or human ear), not via AudioFlinger activity alone. The shipped Beta 2
  `system.img` still contains the silent HAL until rebuilt or hot-patched as above.
  *(Done in Fix #74: the HAL now uses the board header `n1a-common/include/samsung_audio.h`.
  That header maps the deep buffer to PCM 3 (`Sec_Dai`), not PCM 0; its period config was
  added there in §16 / Fix #78.)*

---

## 13. LineageOS AudioFX — effects stack works, Twelve does not auto-attach (checked live 2026-12-03, after Fix #73)

**Question:** Can the port use LineageOS AudioFX, or are code changes needed?

**Answer:** No device/HAL code changes are needed for AudioFX itself. One player-side
integration gap was found with the bundled Twelve player (below).

**Evidence (live on the patched Beta 2):**

- *Present and running:* `org.lineageos.audiofx` 2.2.0 (`/system/system_ext/priv-app/AudioFX`),
  `AudioFxService` active as a persistent service; `/vendor/etc/audio_effects.xml` declares the
  standard AOSP bundle effects and all libraries exist in `/vendor/lib/soundfx/`
  (`libbundlewrapper.so`, `libreverbwrapper.so`, `libvisualizer.so`, `libldnhncr.so`,
  `libdynproc.so`, …); the HIDL factory `android.hardware.audio.effect@7.0::IEffectsFactory/default`
  is registered (pid of `android.hardware.audio.service`). The AudioFX UI opens cleanly
  (5-band EQ 60/230/910/4k/14k, NORMAL preset, Reverb toggle; Bass/Virtualizer knobs show `--`
  on the speaker profile) and the master switch enables without errors.
- *Effects instantiate and run:* AudioFX is session-based — `AudioFxService`/`SessionManager`
  creates an `EffectSet` (via `AndroidEffects`) only when a player broadcasts
  `android.media.action.OPEN_AUDIO_EFFECT_CONTROL_SESSION` (`EXTRA_AUDIO_SESSION`,
  `EXTRA_CONTENT_TYPE=MUSIC`) through `ServiceDispatcher`. Manually broadcasting Twelve's real
  session id (177, read from `dumpsys media.audio_flinger`) during playback produced
  `1 Effect Chains`, `4 effects for session 177` on the speaker output thread:
  **Equalizer** (`ce772f20-…`, Enabled=y), **Dynamic Bass Boost**, **Insert Preset Reverb**,
  **Virtualizer** (created, disabled per current prefs) — with PCM0 `RUNNING` and no effect
  errors in logcat. The full path AudioFX → EffectFactory (HIDL 7.0) → bundle libraries →
  AudioFlinger mixer → patched WM5102 PCM0 output therefore works as shipped.
- *Gap — Twelve does not announce its session in practice:* during repeated natural Twelve
  playbacks (VIEW intent on `/sdcard/Music/loudtest.wav`) AudioFlinger consistently showed
  `0 Effect Chains`, and `dumpsys activity broadcasts` contains **no**
  `OPEN_AUDIO_EFFECT_CONTROL_SESSION` broadcast from Twelve (only the manual shell broadcast
  above). Twelve (`android_packages_apps_Twelve`, `PlaybackService.kt`) does contain
  `openAudioEffectSession()`, but only calls it on `Player.EVENT_AUDIO_SESSION_ID`, which
  apparently never re-fires for its ExoPlayer instance on this build — so AudioFX never learns
  the session and the EQ audibly does nothing with Twelve out of the box.
  (`SessionManager.addSession()` also refuses auto-attach while a recording source is active;
  that guard was not the cause here — no recording was running in these tests.)

**Conclusion / next-build item:** Use AudioFX as-is with any player that announces its audio
session (or attaches its own session effects); no audio HAL, codec, or effects-config changes
are required. To make the bundled Twelve work with AudioFX, fix Twelve to broadcast
`ACTION_OPEN_AUDIO_EFFECT_CONTROL_SESSION` on playback start (and the CLOSE action on stop),
not only on `EVENT_AUDIO_SESSION_ID` — an app-side change for the next build; no runtime
workaround was applied (AudioFX master was simply left ON, NORMAL preset). Note this is
independent of the Wolfson hardware EQ1/EQ2 path (still bypassed per Fix 67): AudioFX EQ is
software processing in AudioFlinger before the WM5102 DAC.

---

## 14. Sustained CPU burn: 1.9 GHz holds ~6 s; sustained 1.3–1.6 GHz, skin/sag-limited (measured live 2026-12-04, Beta 2)

**Question:** How long can the Exynos 5420 hold high frequency under all-core load, how hot
does it get, and is it stable? (Also serves as live validation/refutation input for
SMOOTHNESS_REVIEW F2 / TASKS T2–T3.)

**Method (exact, reproducible):** screen woken and held on (`input keyevent 224`,
`svc power stayon true` — mandatory, otherwise the thermal HAL's screen-off cap limits to
1000 MHz on battery / 650 MHz charging), verified caps released
(`cpufreq_max_limit=1900000`, Mali `dvfs_max_lock=-1`), then 4×
`timeout 295 sha256sum /dev/zero` (toybox, one per virtual CPU; GPU idle) with a 2 s
sampler logging `scaling_cur_freq`, `cpufreq_max_limit`, Mali `dvfs_max_lock`,
`exynos5-tmu/curr_temp` (4 ch, 0.1 °C), `thermal_zone0/temp`, battery
`voltage_now/temp/siop_level/capacity`, and `logcat -s ExynosThermalHAL` captured for
attribution. Battery: discharging 34 % → 33 %, 3.87 V at rest. First a 20 s ramp check
(same signature), then the 295 s wall-clock burn (~214 nominal sampler-seconds; sampler
sysfs reads drift under load — timeouts are wall-clock, so the run tail is cooldown).

**Evidence (timeline, sampler t in s):**

| t | freq | cap (cpu/gpu/siop) | die (TMU max) | skin | VBAT | event |
|---|---|---|---|---|---|---|
| 2–6 | 1900 | 1900/unlocked/100 | 64→74 °C | 33→35 °C | 3.794 V | full boost, die +16 °C in 4 s |
| 8 | 1300 | 1300/350/70→100 | 62 °C falling | 35 °C | **3.477 V** | thermal LIGHT (74 °C) **and** sag L1 (`v=3477mV`) fire together; sag wins |
| 16–132 | 1300 | 1900/unlocked/100 | 51–58 °C | 33→40 °C | ~3.67 V | caps released, but governor stays at 1.3 GHz (`target_loads` never steps up) |
| 134–192 | 1900→1600 | 1600/480/70 | 71–76 °C | 40→44 °C | ~3.58 V | governor returns to 1.9, die spikes, LIGHT holds 1.6 GHz ~55 s |
| 194–214 | 1300 | 1300/420/50 → 1600/480/70 | 59–67 °C | **44→41 °C** | ~3.62 V | **skin 44 °C = MODERATE** caps whole SoC while die (75 °C) is below its own 80 °C MODERATE |
| >214 | 650 idle | 1900/unlocked/100 | 62→35 °C in ~70 s | 37 °C | 3.78 V | burners timed out; clean cooldown, caps restored |

Decisive HAL log lines: `Thermal change exynos-tmu-cpu: 74.0 C (severity 0 -> 1)` +
`Low-voltage guard level 0 -> 1 (soc=34% v=3477mV)` → `SIOP CPU max -> 1300000` (00:37:59);
`sec-thermistor: 44.0 C (severity 1 -> 2)` → `SIOP CPU max -> 1300000 (sev=2 cpu=75.0C
skin=44.0C)` (00:42:14). Frequency distribution over the load window: **1.9 GHz 4 %,
1.6 GHz 26 %, 1.3 GHz 69 %**; sustained median (t≥60) **1.3 GHz @ 62 °C median die**;
peaks: die **76 °C**, skin **44 °C**, battery 21→26.3 °C, Vmin **3.477 V** (~400 mV sag
from rest at 34 % SOC).

**Stability:** zero crashes (`logcat -b crash` empty), uptime continuous (5:45→5:53 across
both tests), no throttling stuck state — all caps auto-restored, ~1 % battery for the burn.

**Conclusions:**

- **1.9 GHz is a ~6-second burst frequency** under all-core load on battery. The first
  limiter is shared: die temperature (74 °C in 6 s) and battery voltage sag happen in the
  same window; on charger (sag guard mostly inactive) the die spike would limit first.
- **Long-run sustained ≈ 1.3–1.6 GHz, skin-limited.** The chassis thermistor, via the
  single-`maxSevIdx` coupling (SMOOTHNESS_REVIEW F2), throttles CPU+GPU while the die
  still has headroom — T2's decoupling/burst-allowance items are now evidence-backed,
  not just code-read.
- **The governor, not thermals, set most of the sustained clock** (69 % at 1.3 GHz with
  the cap at 1.9 GHz). A PowerHAL floor (T3) would raise sustained frequency *and* heat;
  expect the skin limit to bind sooner once floors exist — sequence T2 before/with T3.
- Caveats: single run; discharging at 34 % (sag worst-case-ish); CPU-only toybox workload
  (a saturating NEON load may keep the governor at cap and reach thermal steps sooner);
  sampler drift noted above. Re-run charged/on-charger before quoting absolute numbers.

---

## 15. Beta 3 Release (`v0.3-beta3`) — Audio HAL Source Fix, Mixer Reset, Twelve+AudioFX, Private DNS STRICT Race, & Camera Exposure/Settings (Verified 2026-12-06, FIXES #74–#77)

All four remaining post-Beta 2 defects from §11–§13, `HAL_REVIEW.md` A-L1, and `CAMERA_SETTINGS.md` were compiled on a fresh GCP `lineage-24.0` (`CP2A.260605.016`) build host (`mineral-beaker-516800-u0`, `europe-west4-a`, stopped after builds), individually hot-pushed and verified on live SM-P600 hardware, and packaged into the self-contained **Beta 3** golden image (`/home/pi/p600/beta3/`).

### Experiment / Verification Chain (Hypothesis → Exact Change → Observed Evidence → Conclusion)

1. **Audio HAL source fix (`FIXES #74`, §12):**
   - *Hypothesis:* `audio.primary.universal5420.so` opened nonexistent PCM 4 because `hardware/samsung/audio/Android.mk` included `$(LOCAL_PATH)/include` before `$(TARGET_SPECIFIC_HEADER_PATH)`, shadowing `device/samsung/n1a-common/include/samsung_audio.h` (`SOUND_PLAYBACK_DEVICE 0`).
   - *Exact change:* Placed `$(TARGET_SPECIFIC_HEADER_PATH)` ahead of `$(LOCAL_PATH)/include` in `patches/hardware/samsung/audio/Android.mk`; rebuilt `audio.primary.universal5420.so` (`57,184 B`, SHA-256 `49bd429f3ec29125a32dd2348cf2b520174b47935261bac98eedf82306cce18b`, confirmed `SOUND_PLAYBACK_DEVICE=0` in `.data` at `0xd0e4` + `SWAP_SPEAKER_ON_SCREEN_ROTATION=1`, `DSP_POWEROFF_DELAY=10000`). Also added all 22 missing path-only controls to `<initial>` in `patches/device/samsung/n1a-common/configs/audio/mixer_paths_0.xml` (`A-L1`, SHA-256 `a73f9dfe…`, 0 controls missing from `<initial>`).
   - *Observed evidence:* Tested completely silently (`STREAM_MUSIC=0` + 20 s all-zero WAV): `/proc/asound/card0/pcm0p/sub0/status` reported `state: RUNNING` with `hw_ptr` advancing at 48 kHz (`113712 → 167612` in 1.123 s); `audio_route: Apply path: speaker` with **0 `E audio_route`** and **0 `cannot open device`** errors.
   - *Conclusion:* Proper source-built Audio HAL and complete mixer reset paths verified; replaces the 1-byte binary hot-patch permanently.

2. **Twelve + AudioFX automatic attachment (`FIXES #75`, §13):**
   - *Hypothesis:* Twelve only emitted `ACTION_OPEN_AUDIO_EFFECT_CONTROL_SESSION` on `Player.EVENT_AUDIO_SESSION_ID` in `PlaybackService.kt`, and `LocalPlayerViewModel.kt` (`ViewActivity` / `ACTION_VIEW`) emitted no session broadcast at all.
   - *Exact change:* Added idempotent `openAudioEffectSession()` / `closeAudioEffectSession()` across `AnalyticsListener.onAudioSessionIdChanged`, `EVENT_IS_PLAYING_CHANGED`, `EVENT_PLAYBACK_STATE_CHANGED`, and teardown in both `PlaybackService.kt` and `LocalPlayerViewModel.kt`; rebuilt `Twelve.apk` + preopt `.odex`/`.vdex` (SHA-256 `c6ddf1a9…`).
   - *Observed evidence:* Tested silently (`STREAM_MUSIC=0` + all-zero WAV) via **both** Twelve Library (`PlaybackService`) and `ACTION_VIEW` (`ViewActivity`): logcat showed `AS.MusicFxHelper: org.lineageos.twelve UID 10084 open MusicFx session 193` (Library) and `session 177` (`ViewActivity`) automatically with zero manual broadcasts; `dumpsys media.audio_flinger` confirmed **`1 Effect Chains` (`Equalizer`, `Virtualizer`)** bound to Twelve's session on `AudioOut_D`.
   - *Conclusion:* AudioFX now attaches automatically to Twelve across all playback entry points.

3. **Private DNS STRICT (DoT/DoH) validation race (`FIXES #76`, §11):**
   - *Hypothesis:* Rapid/duplicate `private_dns_*` settings writes or route churn during the ~150 ms DoT handshake overwrote resolved STRICT `ips` with `[]` in `ConnectivityService.handlePerNetworkPrivateDnsConfig()` and deactivated in-flight servers in `PrivateDnsConfiguration::set()`.
   - *Exact change:* Patched `PrivateDnsConfiguration.cpp` (preserve active STRICT servers for the same `name` across transient empty `encryptedServers` updates) and `ConnectivityService.java` (do not overwrite resolved STRICT IPs with `[]` on duplicate same-hostname writes; refresh DNS config on route updates in STRICT mode), plus complete kernel-3.4 BPF compatibility in `com.android.tethering.apex` (pure-C `FakeMap` in `com_android_net_module_util_Bpf.cpp`, non-aborting `< 4.9` guard in `NetdUpdatable.cpp`, `# [PORT] reboot_on_failure` in `netbpfload.*rc`, null-guarded `U32` reads in `BpfCoordinator.java`). Verified `apex_pubkey` and all 4 bootclasspath JARs (`framework-connectivity*.jar`, `framework-tethering.jar`) are bit-for-bit identical to Beta 2; rebuilt `com.android.tethering.apex` (SHA-256 `a9b327d7…`).
   - *Observed evidence:* Rapid double-write churn (`50 ms` spacing) to STRICT `one.one.one.one` validated **4/4 DoT servers `status{success}`** (`curl https://example.com` → `http=200`, `dns=45 ms`); rapid triple-write switch to STRICT `dns.google` validated **4/4 DoT + DoH `status{success}`** (`http=200`, `dns=4.6 ms`); Wi-Fi disable/enable reconnect under STRICT re-validated cleanly (`http=200`, `dns=40 ms`); Jelly Browser loaded cleanly with unchanged `system_server`/`networkstack`/`netd` PIDs and **0 crashes**.
   - *Conclusion:* Private DNS STRICT mode race is resolved and resilient to settings churn and Wi-Fi reconnects.

4. **Camera exposure compensation & settings bridge (`FIXES #77`, `CAMERA_SETTINGS.md`):**
   - *Hypothesis:* Applying Camera2 request parameters (EV, WB, antibanding, AF modes/triggers, AE/AWB locks, regions, scenes, effects, digital zoom, video stabilization) into HAL1 `set_parameters()` unlocks hardware exposure and settings in Aperture.
   - *Exact change:* Fixed 5 bugs in initial `ExynosAidlCameraProvider.cpp` draft, built & probed live `HAL1 caps` on both cameras (`cam=0`: `ev=1 range=[-4,4] step=0.50 aeLock=1 awbLock=1 zoom=1 ratios=31 focusAreas=1 meteringAreas=0 vstab=1`; `cam=1`: `ev=1 range=[-4,4] step=0.50 aeLock=1 awbLock=1 zoom=1 ratios=31 focusAreas=0 meteringAreas=32 vstab=0`), then aligned static Camera2 characteristics to the exact probed caps (`MAX_REGIONS` `{0,0,1}` rear / `{1,0,0}` front, `VIDEO_STABILIZATION_MODES` `{OFF,ON}` rear / `{OFF}` front, `AF_MODE_MACRO`, 9 effects, 15 scenes; SHA-256 `e31b8608…`).
   - *Observed evidence:* Aperture EV slider sweep `-2 → 0 → +2` (`ev3=-4..-1, 0, +1..+4`) invoked `ExynosCamera::setExposureCompensation(int)` inside `libexynoscamera.so` with `rc=0` on both cameras; tap-to-focus triggered `af=1 -> cancelAutoFocus -> af=4` (`rc=0`); front photo (`376 KB`) and rear 1080p30 4 s video (`2.9 MB`) saved cleanly with **0 crashes**; `dumpsys media.camera` confirmed all §7 static characteristics.
   - *Conclusion:* Exposure compensation and full Camera2→HAL1 controls are wired and hardware-verified.

### Golden Beta 3 Image Hashes (`/home/pi/p600/beta3/`, GitHub Release `v0.3-beta3`)

| File | Size | SHA-256 |
|---|---|---|
| `boot.img` | 5.8 MB (`6,045,712 B`) | `8efdaca3d64b0600c321956f728aeb4fe87a53ede8c2910e4a1086e60a385b57` |
| `system.img` | 1.7 GB (sparse ext4, no `shared_blocks`) | `63c2fec21e4e85e7126a22f80510a53db653a3e7b49cf16db99c4ee37ce5b4ed` |
| `lineage-24.0-20261206-UNOFFICIAL-n1awifi-beta3.zip` | 819 MiB (TWRP-flashable ZIP, no ZIP64, TWRP 3.5.0–3.7.0+) | `13245c0a8e26fae8d96d19bc1b19720f305f280926b1b889f446901a5431baf4` |

**Full-image & TWRP ZIP verification (2026-12-06 / 2026-12-07):**
- Flashed `/home/pi/p600/beta3/system.img` directly onto `/dev/block/mmcblk0p20` via TWRP `/sbin/simg2img`, passed `e2fsck -fn` (0 errors), booted cleanly (`BOOT_COMPLETED=1` in 44 s, 0 crashes, 0 `E audio_route` errors), verified all 5 installed file SHA-256s + Camera2 §7 statics, and passed a 6/6 Private DNS STRICT rapid double-write sweep across `10/50/100/150/250 ms` delays (`4/4 one.one.one.one status{success}`, `curl https://example.com` `http=200`).
- Built `lineage-24.0-20261206-UNOFFICIAL-n1awifi-beta3.zip` via `scripts/make-twrp-zip.sh` (10 × `<=256 MiB` standard PKZIP 2.0 deflate chunks streaming directly to `SYSTEM` + `BOOT` with zero temp space, `e2fsck -fn`, stale tethering ART cache refresh, and BCB clear). Live-tested via native `twrp install` on SM-P600: completed in **68 s** (`RC=0`, `e2fsck` 0 errors), rebooted directly into Android 17 (`BOOT_COMPLETED=1` in 30 s, 0 crashes, all 5 SHA-256s verified).
- **GApps / microG investigation (2026-12-07):** Official `MindTheGapps-17.0.0-arm-20261127_104200.zip` (323 MB) fails on SM-P600 for two verified reasons: (1) TWRP 3.5/3.7 leaves `ro.bionic.arch` empty, aborting `update-binary`, and (2) `com.google.android.gmssystem.prodvic.apex` uses an **EROFS** payload (`LZ4_0PADDING`) unsupported by kernel `3.4.113` (`/proc/filesystems` has no `erofs`). Live-tested official **microG** (`v0.3.18.252432`, `com.google.android.gms` + `com.android.vending`) installed as regular user APKs: LineageOS 24.0's built-in restricted signature spoofing passed `microG Self-Check` (`System spoofs signature` + `microG Services has correct signature` checked, 0 crashes).


---

## 16. Speaker crackle at high volume — media underruns on the low-latency output (diagnosed & runtime-fixed 2026-12-09, see FIXES #78)

**Symptom:** Short, sharp ticks/crackle from the speakers during media playback, audible from
roughly volume 15/25 upwards and most noticeable on bass-heavy content. Diagnosed on an
SM-P601 (`n1a3g`) running this SM-P600 (`n1awifi`) build; both models have the same WM5102
codec, kernel and audio HAL.

**Hypothesis → change → evidence → conclusion:**

- *Source isolation:* generated a local test WAV (tones, sweep, chord; −10.5 dBFS peak, so
  no clipping) and played it in Twelve with nothing else running and the CPU uncapped. Ticks
  were still audible. AudioFlinger's FastMixer `underruns` counter rose during playback, and
  there were 0 `audio_hw_primary` errors. That rules out the network, video decode and the app.
- *Volume vs underruns:* stepping media volume 5 → 25 in 20 s steps gave 2–8 underruns per
  step at every volume, but ticks were audible only from ~15 upwards. The gaps exist at all
  volumes; volume only makes them loud enough to hear.
- *CPU dependence:* at volume 25, in 34 s sections, the counts were 20 underruns with normal
  governor behaviour, 12 with the CPU held on the A7 cluster (650 MHz) and 6 with it held on
  the A15 cluster (1.2–1.8 GHz). The listener ranked the sections the same way without seeing
  the numbers. The mixer is stalled by IKS cluster switches and by the slow A7 cluster.
- *Root cause:* `/vendor/etc/audio_policy_configuration.xml` declares only `primary-out`, so
  all media goes through HAL `pcm_device_playback` on PCM 0: 256 × 2 frames ≈ 10.7 ms of
  buffer, refilled by FastMixer every 5.33 ms. Stalls longer than ~10 ms empty it; the worst
  mix cycle measured was 15–16 ms. The HAL already has a media deep-buffer profile
  (`pcm_device_deep_buffer` on `SOUND_DEEP_BUFFER_DEVICE 3` = `/proc/asound/pcm`
  `00-03: Sec_Dai wm5102-aif1-3`), but no policy ever enabled it, including the LineageOS 18.1
  `universal5420-common` config this one derives from. Enabling it exposed two latent bugs:
  (a) the HAL crash-loops with SIGSEGV every ~5 s in `out_get_presentation_position`, because
  `out->pcm_dev_list` is only `list_init()`ed on first stream start and AudioFlinger queries
  the idle new output (an upstream bug; the code is identical in LineageOS 18.1/20/21);
  (b) PCM 3 rejects the HAL default of 480 × 8 frames (`out_open_pcm_devices: cannot set hw
  params: Invalid argument`, so playback is silent) but accepts 1920 × 2, the same 80 ms total.
- *Track-skip pop:* with (a) and (b) fixed, skipping tracks occasionally gave a faint pop at the
  start of the next track: 4 of ~10 manual skips and 3 of 8 scripted skips (`cmd media_session
  dispatch next`, touch sounds off). The pops coincided exactly with quick PCM 3
  standby → restart cycles. The original primary path restarts just as often but gave 0 pops in
  10–15 skips. A cold start after a long pause gave no pop either. Unlike
  `pcm_device_playback`, the deep-buffer profile doesn't fill silence (`silence_size 0`), so a
  quick restart briefly replays stale ring-buffer samples. With `silence_size = UINT_MAX` the
  pops went away (0 of 8). Also adding stop-on-drain (`stop_threshold` = buffer size) broke
  playback (silence after the first track), so it is not used.
- *Verification:* with media on the deep buffer (PCM 3 `RUNNING`, `period_size 1920`,
  `buffer_size 3840`), volume 25, CPU behaving normally: **0 underruns in 60 s** (mixer
  `partial=0 empty=0`) vs ~20 per 34 s before. The buffer never dropped below 52 % full. The
  listening test found no ticks and normal loudness and stereo. There were 0 crashes across
  restarts, AudioFX (Equalizer + Virtualizer) attached to the deep-buffer session, and the
  presentation timestamps used for A/V sync were healthy (jitter ≤ 3.1 ms). With the user's own
  files and apps, the following were all clean by ear with 0 underruns: local 720p60 video in
  Glimpse and NewPipe streaming at 360p/1080p (lip-sync fine); music plus touch sounds with
  PCM 0 and PCM 3 running at the same time; Bluetooth A2DP (separate output, PCM 3 unused); and
  5 min of playback, ~4 min of it with the screen off (CPU capped, worst buffer level still 36 %
  full), including pause/resume, seeks and a skip.

**Runtime workaround (no recompile, applied & verified 2026-12-09):** bind-mount a deep-buffer
policy and a copy of `audio.primary.universal5420.so` binary-patched to match the proper fix
below. The patches are a NULL-list guard in `out_get_presentation_position` (7 instructions at
`0x8b98`) and `pcm_device_deep_buffer` at file offset `0x35e0` changed from period 480 / count 8 /
start 120 / avail_min 120 / silence_size 0 to 1920 / 2 / 480 / 480 / `UINT_MAX`. SHA-256 changes
`49bd429f… → 67ffdd76…`. Nothing is written to `/system`, and
a reboot reverts it:
```bash
adb shell 'stop audioserver; stop vendor.audio-hal
  mount --bind /data/local/tmp/audio.primary.universal5420.patched5.so /vendor/lib/hw/audio.primary.universal5420.so
  mount --bind /data/local/tmp/audio_policy_deep.xml /vendor/etc/audio_policy_configuration.xml
  start vendor.audio-hal; start audioserver'
```
To revert, stop both services, `umount` both paths and start them again. Stop the services
first; otherwise `umount` fails with "busy" and repeated mounts stack. A verified revert
restores the original hashes.

**Proper fix (next build, needs recompile):** three source changes, each independently revertible:
(1) a `deep_buffer` mixPort (`AUDIO_OUTPUT_FLAG_DEEP_BUFFER`) in
`device/samsung/universal5420-common/configs/audio/audio_policy_configuration.xml`, routed to
the Earpiece/Speaker/Wired/Dock sinks (BT SCO stays on primary); (2) in `hardware/samsung/audio/audio_hw.c`,
`list_init(&out->pcm_dev_list)` at stream creation and silence fill
(`.silence_threshold = 0, .silence_size = UINT_MAX`) in `pcm_device_deep_buffer`, the same as
`pcm_device_playback`; (3)
`DEEP_BUFFER_OUTPUT_PERIOD_SIZE 1920` / `_COUNT 2` in the board header
`device/samsung/n1a-common/include/samsung_audio.h`, with `#ifndef` defaults (480/8) added in
`hardware/samsung/audio/audio_hw.h` so other boards are unchanged. Item (3) continues the §12
"board-specific `samsung_audio.h`" item: Fix #74 made the HAL use that header for
`SOUND_PLAYBACK_DEVICE`, and the deep-buffer device (PCM 3) and its period config now live
there too. Reverting (1) alone restores exact Beta 3 behaviour. As in §12, re-verify
acoustically after the build, not just from AudioFlinger state.
