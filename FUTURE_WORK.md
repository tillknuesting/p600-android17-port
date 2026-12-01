# Samsung SM-P600 (`n1awifi`) — Potential Future Work (Shelved)

> **Status:** Shelved as of 2026-11-30 (Run 31). All three feasibility studies below were verified directly against the live SM-P600 hardware, binaries, and Android 17 / LineageOS 24.0 requirements.

---

## Summary Comparison

| Initiative | Feasibility | Estimated Effort | Confidence / Risk | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **1. GPS (`gpsd` + `gnss@1.0`)** | **DONE (Run 33)** | Completed (~25 min) | Verified live | `libgpssh.so` + patched `gpsd` + `gnss@1.0` live on BCM47521 (`FIXES.md` #57) |
| **2. Camera (`IMX134` + `S5K6B2`)** | **DONE (Run 34)** | Completed | Verified live | Custom AIDL V1 `LEGACY` HAL3 provider wrapping Exynos 5420 HAL1 + Aperture (`FIXES.md` #58) |
| **3a. Mainline Linux `6.18 LTS` / `6.12 LTS` (Linux / postmarketOS)** | Viable | **~80–160 hrs** *(1–2 mos part-time)* | Medium–High risk | Must write `n1awifi.dts` from scratch; highest risk is `lsl122dl01` eDP TCON + `max77803` charging |
| **3b. Full Android 17 on Mainline `6.18 LTS` / `6.12 LTS`** | Viable (Major Project) | **~150–300 hrs** *(2–4 mos part-time)* | High risk | Everything in 3a + full graphics/HAL stack replacement (Mesa Panfrost + `drm_hwcomposer` + `minigbm` + open HALs); Camera still dead |

---

## 1. GPS (`gpsd` + `android.hardware.gnss@1.0`)

### What Already Works / Exists
* Kernel & hardware nodes are active right now on `3.4.113`:
  * Broadcom GNSS UART `/dev/ttySAC1` (921600 baud)
  * `/sys/devices/virtual/sec/gps/GPS_PWR_EN` and `GPS_HOST_WAKE`
  * `/vendor/etc/gps.xml`
* `/vendor/lib/hw/gps.universal5420.so` (clean C/`libstlport.so` deps only) and `android.hardware.gnss@1.0-service.universal5420` already build and run.

### Verified Blockers (Binary Audit of `/vendor/bin/gpsd`, 2014 KitKat Blob)
1. **Unused `DT_NEEDED: libicuuc.so`:** `readelf` confirms `gpsd` imports **zero** ICU symbols — removable via `patchelf --remove-needed libicuuc.so` (or an empty stub `.so`).
2. **Shim not loaded:** `TARGET_LD_SHIM_LIBS` (`/vendor/bin/gpsd|/vendor/lib/libshim_gpsd.so`) is inactive in Android 17's linker. Fix via `patchelf --add-needed libshim_gpsd.so /vendor/bin/gpsd` or `setenv LD_PRELOAD /vendor/lib/libshim_gpsd.so` in `init.universal5420.rc`.
3. **Runtime `SIGSEGV` with existing `libshim_gpsd.so`:** `gpsd` imports ~10 legacy Android C++ symbols (`SensorManager` / `SensorEventQueue` / `android::Looper` / `elapsedRealtime`) plus OpenSSL `SSL_*` calls:
   * `_ZN7android9SingletonINS_13SensorManagerEE5sLockE` and `sInstance` are shimmed as functions instead of objects in the legacy `libshim_gpsd.cpp`.
   * `SSL_CTX_ctrl` is shimmed as a null function pointer even though BoringSSL `libssl.so` already exports it.
   * `android::Looper` ABI (`Looper(bool)`, `addFd`, `removeFd`, `pollAll`) changed since KitKat and may need a clean ABI-matched stub if `SensorManager` shimming alone isn't sufficient.

### Implementation Plan (If Resumed)
1. Fix `libshim_gpsd.cpp` (real object symbols for `sLock`/`sInstance`, drop bogus `SSL_CTX_ctrl` stub, check `Looper` tombstone if it still faults).
2. Patch `gpsd` with `patchelf --remove-needed libicuuc.so --add-needed libshim_gpsd.so`.
3. Re-enable `service gpsd` in `/vendor/etc/init/hw/init.universal5420.rc`, restore `vendor.gnss_service` init `.rc`, and restore `android.hardware.gnss@1.0` in `/vendor/etc/vintf/manifest.xml`.
4. Verify NMEA output and satellite lock.

---

## 2. Camera (Rear 8 MP `IMX134` + Front 2 MP `S5K6B2`)

### What Already Exists
* Kernel FIMC-IS drivers (`/dev/video*`) and firmware are intact on `3.4.113`.
* Core Exynos vendor libraries (`libexynosutils.so`, `libexynosv4l2.so`, `libexynosgscaler.so`, `libexynosscaler.so`, `libvdis.so`, `libsecnativefeature.so`, `libion.so`, `libexpat.so`) are already present in `/vendor/lib/`.
* Legacy HIDL camera interfaces (`hardware/interfaces/camera/provider/2.4`, `camera/device/1.0`) and `hardware/samsung_slsi/exynos5420/libcamera` still exist in the LineageOS 24.0 source tree.

### Verified Blockers (Binary Audit of `libexynoscamera.so`)
1. **Missing `/vendor/lib/` dependencies:**
   * Missing `libcsc.so` and `libhwjpeg.so` (straightforward — vendor builds can be enabled in the Exynos5420 tree).
   * Missing `libpower.so` (removed in newer Android — needs a tiny stub shim).
   * Missing `libcamera_client.so` and `libcamera_metadata.so` in vendor (platform-only — needs `libshim_camera`, currently commented out in `device-tree/device-common.mk`, plus vendor `libcamera_metadata`).
   * Missing `libexynoscamera_plugin.so` (check if needed at runtime or optional).
2. **Re-enabling HAL1 build:** Remove `PRODUCT_NO_CAMERA := true` and fix C++20/vendor compilation for `camera.universal5420`, `camera.device@1.0-impl.exynos5420`, and `android.hardware.camera.provider@2.4-impl.exynos5420`.
3. **Android 17 `cameraserver` HAL1 compatibility (highest risk):** AOSP progressively deprecated/pruned HAL1 paths across Android 14–17. Expect debugging around `libcameraservice` HAL1 registration, ION/NV21 preview buffer mapping (`GRALLOC_USAGE_CAMERA_RESERVED` is currently stubbed to `0` in `hals/gralloc.cpp`), and JPEG/video encoding paths.
4. **App layer:** LineageOS Aperture expects Camera2/HAL3; HAL1 typically needs Camera1-compatible apps or AOSP's HAL1 shim (video recording is usually the hardest part to stabilize).

---

## 3. Porting to a Modern Mainline Linux LTS Kernel (`6.18 LTS` / `6.12 LTS`)

### Android 17 / LineageOS 24.0 Kernel Alignment
* **Latest matching Android 17 LTS kernel:** **Linux `6.18 LTS`** (`android17-6.18`, supported to ~2030).
* **Secondary matching LTS:** **Linux `6.12 LTS`** (`android16-6.12`, widely used in LineageOS 23/24 and postmarketOS).
* **AOSP native eBPF floor:** **Linux `5.10 LTS+`** (`KernelUtils.h` hardcodes `KVER(5, 10, 0)`).
* **Critical 32-bit ARMv7 catch:** Google's official `android17-6.18` / `android16-6.12` **GKI** kernels are **`arm64`-only**. However, **upstream Linux `6.18 LTS` and `6.12 LTS`** still fully support 32-bit `arch/arm`, Exynos 5420, and Mali-T628 Panfrost, and already include Android's required kernel primitives (`binder`/`binderfs`, `eBPF`, `cgroup v2`, `PSI`, `userfaultfd`, `memfd`, `SELinux`). Thus the right target is **upstream Linux `6.18 LTS` (or `6.12 LTS`) built for `arch/arm`** with Android Kconfig flags enabled.
* **No intermediate vendor path exists:** Samsung never shipped `3.10`/`3.18` for Exynos 5420 `lt03`; porting means jumping directly from non-DT `3.4.113` to mainline `6.18 LTS` / `6.12 LTS`.

### Live-Verified SM-P600 Hardware & Mainline Driver Audit
Enumerated directly from `/sys/bus/i2c/devices/*`, `/proc/asound/cards`, `/sys/class/lcd/`, and `/sys/class/backlight/` on the SM-P600:

| Subsystem | Exact Hardware on SM-P600 | Mainline (`6.12` / `6.18 LTS`) Driver Status | Bring-Up Risk |
| :--- | :--- | :--- | :--- |
| **SoC** | Exynos 5420 (4× A15 + 4× A7, ARMv7 LPAE) | **Upstream** (`arch/arm/boot/dts/samsung/exynos5420.dtsi` — MCPM big.LITTLE, GIC, clocks, DW-MMC, USB, UART/I2C/SPI, thermal, power domains; proven on Chromebook 2 `peach-pit`/`peach-pi`) | Low |
| **GPU** | ARM Mali-T628 MP6 (Midgard) | **Upstream** (`CONFIG_DRM_PANFROST` + Mesa Panfrost, GLES 3.1, eliminates proprietary 2015 Mali blobs) | Medium *(Midgard runtime PM / Exynos power domains + 32-bit Android Mesa integration)* |
| **Bootloader** | Samsung `S-Boot P600XXSDRI1` | Legacy non-DT ATAGS bootloader; ignores `boot.img` cmdline | Medium *(requires `CONFIG_ARM_APPENDED_DTB` + `CONFIG_ARM_ATAG_DTB_COMPAT`, or chainloading `uniLoader` / U-Boot)* |
| **Board DTS** | `n1awifi` / `lt03wifi` | **Missing upstream** — must write `exynos5420-n1awifi.dts` from scratch referencing `exynos5420.dtsi`, `exynos5420-peach-pit.dts`, and Samsung 3.4 `board-universal5420-*.c` | High |
| **Main PMIC** | `7-0009: max77802` (`i2c-7`) | **Upstream** (`max77802` regulators, RTC, 32 kHz clocks — same PMIC as `peach-pit`) | Low |
| **Display** | `s5p_dp` eDP 2560×1600 (`PSR=1`) + `24-002c: lp8556` + `24-0030: lsl122dl01` TCON (`i2c-gpio24`; backlights `panel` + `tcon`) | `exynos_drm`, `exynos_dp` (Analogix DP), and `ti-lp855x` are upstream — **but Samsung `lsl122dl01` TCON init & PSR/power sequencing are NOT** | **Very High** *(primary black-screen risk)* |
| **MUIC / Charger / Fuel Gauge** | `17-0066: max77803` (`i2c-gpio17`, sub-addrs `0x25`/`0x48`/`0x67`) + `18-0036: sec-fuelgauge` (`i2c-gpio18`) | Sibling drivers exist (`max77693`, `max17040`/`max17042`), but `max77803` needs DT/driver adaptation | **High** *(charging/thermal safety critical)* |
| **Touchscreen** | `0-004a: Atmel MXT1664S` (`i2c-0`) | **Upstream** (`atmel_mxt_ts`) | Low |
| **S-Pen** | `8-0056: wacom_g5sp_i2c` (`i2c-8`) | Partial (`wacom_i2c` upstream; Samsung G5SP hover/pressure/button/GPIO quirks need porting) | Medium |
| **Wi-Fi / Bluetooth** | Broadcom `BCM4335`/`BCM4339` (SDIO + `/dev/ttySAC0`) | **Upstream** (`brcmfmac` + `hci_bcm` serdev, reuses existing firmware blobs) | Low–Medium |
| **Sensors (5 chips)** | `3-0018: bma255`, `3-0068: bmg160`, `3-000c: ak8963c`, `3-0010: cm3323`, `4-0028: sx9500` | **All 5 upstream as IIO drivers** (`bmc150-accel`, `bmg160`, `ak8975`, `cm3323`, `sx9500`) | Low on Linux / Medium on Android *(needs IIO Sensors HAL)* |
| **Audio** | `AdonisUniv Sound Card` (Wolfson `wm5102` Arizona codec + Exynos I2S) | `wm5102` codec & Exynos I2S **upstream**, but board routing (amp, mic bias, jack detect) must be written in DT/ASoC + new Android TinyALSA HAL | Medium–High |
| **Video Decode / MHL** | `MFC v6` + `10-0039..64: sii8240` (`i2c-10`) | Upstream (`s5p-mfc`, `sil-sii8620` lineage); Android needs V4L2 Codec2 HAL | Medium |
| **Camera / IR / GPS** | `FIMC-IS` (`IMX134` / `1-0035: S5K6B2`), `22-006c: ice4` IR FPGA (`i2c-gpio22`), `BCM4752` | **No mainline support** (Exynos 5420 FIMC-IS ISP firmware protocol & `ice4` FPGA are proprietary/closed) | **Effectively dead** |

### Phased Roadmap (If Resumed Later)
1. **Phase 1 — Boot to Serial/USB Shell (~20–40 hrs):** Appended-DTB or `uniLoader`/U-Boot chainload, minimal `exynos5420-n1awifi.dts` (RAM, `max77802`, UART, DW-MMC eMMC, USB gadget ADB/RNDIS, SMP/MCPM).
2. **Phase 2 — Display + Panfrost + Touch (~40–80 hrs):** Port `lsl122dl01` TCON init, panel power sequencing, eDP timings, PSR, and `lp8556` onto `exynos_drm`/`exynos_dp`; enable `CONFIG_DRM_PANFROST` + power domains and `atmel_mxt_ts`.
3. **Phase 3 — Peripherals (~40–80 hrs):** Bring up `brcmfmac` Wi-Fi, `hci_bcm` BT, `max77803` USB/charging + fuel gauge, `wm5102` ASoC audio, `wacom_g5sp` S-Pen, and the 5 IIO sensors.
4. **Phase 4 — Android 17 Integration (~30–60 hrs, *skipped for postmarketOS*):** Replace legacy 3.4 Mali/gralloc0/HWC1/sensors/audio binary blobs with **Mesa3D Panfrost + `minigbm` + `drm_hwcomposer`**, IIO Sensors HAL, TinyALSA/AOSP Audio HAL, standard `hci_bcm` BT HAL, and V4L2 Codec2.

### Strategic Takeaway
* **Payoff:** Eliminates every 3.4 kernel workaround (`eBPF`, `cgroup v2`, `devtmpfs`, `userfaultfd` ART GC, `statx`, `binderfs`, enforcing SELinux, open-source Panfrost/Mesa) and future-proofs Android 18/19+.
* **Recommended entry point if ever pursued:** Bring up hardware on **postmarketOS** (pure mainline Linux `6.12 LTS` / `6.18 LTS`, referencing `google-peach-pit` and `samsung-chagallwifi`) before tackling Android's HAL replacement.

---

## 4. Other Housekeeping Ideas (Low Effort)
* **Build a single clean `system.img`:** Currently Runs 11–31 overlays were pushed live onto `/system` and `/vendor`; baking all patches + Run 31 optimizations cleanly into a fresh `mka systemimage` gives a reproducible single-flash image.
* **Back up the working Run 31 `/system` partition** via TWRP/dd as a known-good golden snapshot before any future experiments.
