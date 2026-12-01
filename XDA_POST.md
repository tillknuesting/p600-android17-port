# XDA Developers Forum Post Draft

**Suggested Thread Title:**
`[ROM][UNOFFICIAL][17][n1awifi] LineageOS 24.0 (Android 17) for Samsung Galaxy Note 10.1 2014 Edition (SM-P600) [Beta 2]`

---

```markdown
[CENTER][SIZE=6][B]LineageOS 24.0 (Android 17) for Samsung Galaxy Note 10.1 2014 Edition (SM-P600 / n1awifi)[/B][/SIZE]
[SIZE=4][B]Unofficial Port — Beta 2[/B][/SIZE][/CENTER]

[CODE]
/*
 * Your warranty is now void (it expired over a decade ago anyway).
 *
 * I am not responsible for bricked devices, dead eMMC chips, thermonuclear war,
 * or you getting fired because the alarm app failed. Please do some research
 * if you have any concerns about features included in this ROM before flashing it!
 * YOU are choosing to make these modifications.
 */
[/CODE]

[SIZE=5][B]Overview[/B][/SIZE]
This is an unofficial port of [B]LineageOS 24.0 (Android 17, Build CP2A.260605.016)[/B] for the 2013 [B]Samsung Galaxy Note 10.1 (2014 Edition) Wi-Fi (SM-P600 / n1awifi)[/B] — Exynos 5420 (ARMv7 32-bit, 4× Cortex-A15 + 4× Cortex-A7), Mali-T628 MP6, 3 GB RAM, 2560×1600 eDP panel.

Bringing Android 17 onto a 13-year-old ARMv7 tablet running Linux kernel [B]3.4.113[/B] (with no eBPF, no devtmpfs, no Vulkan, and legacy HWC1/gralloc0/Camera HAL1 blobs) required extensive bionic, init, SELinux, netlink, Codec2, InputFlinger, and custom AIDL HAL engineering. Everything listed under "What Works" below has been tested and verified directly on real SM-P600 hardware.

[SIZE=5][B]Screenshots[/B][/SIZE]
[SPOILER="Click to view screenshots (2560x1600 captured live on SM-P600)"]
[B]About Tablet — Android 17 / LineageOS 24.0 on Kernel 3.4.113:[/B]
[IMG]https://raw.githubusercontent.com/tillknuesting/p600-android17-port/main/screenshots/01-android17-about-kernel.png[/IMG]

[B]Jelly Browser over 5 GHz Wi-Fi:[/B]
[IMG]https://raw.githubusercontent.com/tillknuesting/p600-android17-port/main/screenshots/04-browser-wikipedia.png[/IMG]

[B]Home Screen & App Drawer:[/B]
[IMG]https://raw.githubusercontent.com/tillknuesting/p600-android17-port/main/screenshots/02-home-screen.png[/IMG]
[IMG]https://raw.githubusercontent.com/tillknuesting/p600-android17-port/main/screenshots/03-app-drawer.png[/IMG]

[B]"Never" Screen Timeout (Picture Frame Mode):[/B]
[IMG]https://raw.githubusercontent.com/tillknuesting/p600-android17-port/main/screenshots/05-screen-timeout-never.png[/IMG]
[/SPOILER]

[HR][/HR]

[SIZE=5][B]What Works (Hardware-Verified)[/B][/SIZE]
[LIST]
[*][B]Clean Fast Boot & Stability:[/B] Cold boots to full Android 17 / LineageOS 24.0 UI in ~40–50 seconds with zero crashes and clean ext4 (`shared_blocks` disabled for TWRP R/W safety).
[*][B]Display & Graphics (60.00 Hz Native):[/B] Full 2560×1600 native 60 Hz output via vendor Exynos 5420 HWC1 hardware overlays (`hwcomposer.exynos5.so` + `libhwc2on1adapter`) and Mali-T628 MP6 OpenGL ES 3.1 (blurs disabled for GPU headroom; 4.7× lower scroll jank vs initial bring-up).
[*][B]Brightness, Auto-Brightness & Capacitive Touchkeys:[/B] Custom AIDL V2 Lights HAL (`android.hardware.light-service.samsung`) driving eDP backlight, `CM3323` ambient light sensor, and touchkey LEDs.
[*][B]Picture Frame / Always-On Mode ("Never" Screen Timeout):[/B] Added a true [B]Never[/B] option in [I]Settings → Display → Screen timeout[/I] (keeps display bright indefinitely with no dim/sleep timer scheduled; manual Power button sleep still works normally).
[*][B]S-Pen (Wacom G5SP EMR) & Multi-Layer Palm Rejection:[/B]
  [LIST]
  [*]True [B]DIRECT[/B] touch-screen stylus input (fixed legacy `sec_e-pen.idc` case bug that broke pointer mode), physical pressure (0..1.0), hover distance, Android 17 low-latency motion prediction, stylus pointer icon, stylus handwriting, and capacitive Back/Recents keys.
  [*]Multi-layer palm rejection in `libinputflinger.so`: hardware Atmel `MXT1664S` T42 `ABS_MT_PALM` detection + hover/touch stylus-over-touch palm blocking with a 350 ms post-liftoff cooldown (runtime-tunable via `persist.sys.spen.palm_reject` and `persist.sys.spen.palm_cooldown_ms`).
  [/LIST]
[*][B]Dual-Band Wi-Fi (2.4 GHz + 5 GHz):[/B] Broadcom `BCM4335` (`bcmdhd`) with full 2.4 GHz and 5 GHz scanning, WPA2/WPA3, auto-reconnect on boot, DHCP IPv4 + IPv6, and full internet/browser connectivity (fixed Android 17 `Nl80211Native` firmware-up wiphy ordering, `NL80211_ATTR_SCAN_FLAGS`, `ServiceWifiResources` 5 GHz flag, kernel 3.4 `RTM_NEWADDR`/`IFA_FLAGS`, and eBPF-less `BpfNetMapsUtils` null-safety).
[*][B]Bluetooth:[/B] Broadcom `BCM4335` (`bcm4335_V0105.0552.hcd`) with factory MAC from `/efs/bluetooth/bt_addr`.
[*][B]Audio (Stereo Speakers, Headphones & Microphone):[/B] Wolfson `WM5102` 48 kHz audio mixer with clean stereo speaker playback, 3.5 mm headphone jack, built-in microphone recording, and AudioFX.
[*][B]Rear (8 MP) & Front (2 MP) Cameras + Flash/Torch + Continuous Video Recording:[/B]
  [LIST]
  [*]Custom Android 17 AIDL V1 Camera Provider (`android.hardware.camera.provider-service.exynos5420`) wrapping Samsung's Exynos 5420 HAL1 stack (`SONY_IMX134` Rear + `SLSI_S5K6B2YX` Front) with LineageOS Aperture.
  [*]Aspect-preserving center-crop in viewfinder/video streams (zero preview squishing or stretching).
  [*]Full Rear & Front continuous H.264 + AAC MP4 video recording via Codec2 (`c2.android.avc.encoder` + `c2.android.aac.encoder` with kernel 3.4 `VM_PFNMAP` linear output buffer fix) + Gallery (`Glimpse`) persistence.
  [*]Hardware Exynos MFC v6 OMX decoders (`OMX.Exynos.{AVC,MPEG4,VP8,WMV}.Decoder`) active for smooth hardware video playback.
  [/LIST]
[*][B]Web Browsing (`Jelly` / System WebView):[/B] Loads modern web pages over Wi-Fi with isolated WebView renderer processes working cleanly on kernel 3.4 unified cgroups.
[*][B]Vibrator / Haptics:[/B] Custom Android 17 AIDL V2 Vibrator HAL (`android.hardware.vibrator-service.exynos5420`) driving `max77803_haptic` with hardware PWM amplitude scaling and native haptic effects (`CLICK`, `DOUBLE_CLICK`, `TICK`, `HEAVY_CLICK`, etc.).
[*][B]IR Blaster:[/B] Custom Android 17 AIDL V1 ConsumerIR HAL (`android.hardware.ir-service.exynos5420`) driving the Lattice `ice4` IR FPGA (20–60 kHz).
[*][B]Thermal Protection, SIOP & Low-Battery Voltage-Sag Guard:[/B]
  [LIST]
  [*]Custom Android 17 AIDL V3 Thermal HAL (`android.hardware.thermal-service.exynos5420`, zero wakelocks, `CLOCK_MONOTONIC` deep-sleep safe) reading CPU TMU (4-ch), GPU, skin thermistor, and battery temperature.
  [*]Screen-off charging overheat guard (locks unattended screen-off charging to Cortex-A7 @ <0.8 W).
  [*]Low-battery / low-voltage sag blackout guard: steps CPU/GPU ceilings smoothly when aged-battery voltage sags (`SOC ≤ 15%` or `< 3.55 V` → `1.3 GHz / 350 MHz`; `SOC ≤ 8%` or `< 3.45 V` → Cortex-A7 `650 MHz / 266 MHz` with hysteresis) to prevent eDP backlight brownout flashes during app switching.
  [/LIST]
[*][B]GPS / GNSS:[/B] Broadcom `BCM47521` over `/dev/ttySAC1` via `android.hardware.gnss@1.0` + patched `gpsd`.
[*][B]Sensors (13 Total):[/B] Accelerometer/Gyroscope (`BMI055`), Magnetometer (`AK8963C`), Ambient Light (`CM3323`), plus fused orientation/rotation sensors.
[*][B]Lockscreen Security & Gatekeeper:[/B] PIN/Pattern/Password lockscreen (`gatekeeper@1.0` + `keymaster@4.1`).
[*][B]USB ADB & MTP / TWRP Recovery Reboot.[/B]
[/LIST]

[HR][/HR]

[SIZE=5][B]What Does NOT Work / Known Limitations[/B][/SIZE]
[LIST]
[*][B]SELinux is Permissive:[/B] Required on Linux kernel 3.4.113 (precompiled policy has Android 17 `AVTAB_XPERMS_NLMSG` stripped for kernel 3.4 compatibility, and legacy blobs/kernel lack newer SELinux classes).
[*][B]Widevine DRM (Netflix/Disney+ HD):[/B] Legacy HIDL Widevine 1.1 is intentionally disabled due to incompatibility with Android 17; Clearkey AIDL DRM works.
[*][B]No Vulkan (OpenGL ES 3.1 Only):[/B] Hardware limitation of the Mali-T628 MP6 (Midgard) GPU.
[*][B]32-bit ARMv7 Only:[/B] Hardware limitation of the Exynos 5420 SoC. Apps that have dropped `armeabi-v7a` support cannot be installed (stick to `armeabi-v7a` APKs / F-Droid / Aurora Store configured for 32-bit ARM).
[*][B]Hardware Video Encoding (MFC OMX Encoder):[/B] Legacy `OMX.Exynos.*.Encoder` is disabled because Android 17 `GraphicBufferMapper` rejects `mapper.lock()` on multi-planar YUV camera surfaces; video recording uses software `c2.android.avc.encoder` on the quad-core Cortex-A15 instead (hardware MFC decoders remain enabled for playback).
[*][B]No eBPF Traffic/Data-Saver Accounting:[/B] Linux 3.4 has no `__NR_bpf`; BPF firewall/traffic maps gracefully no-op so networking works normally without crashes, but per-app BPF Data Saver / firewall chains are inactive.
[*][B]Recovery Partition Size Limit:[/B] The SM-P600's `RECOVERY` partition is only 8 MB, so Android 17's Lineage Recovery (13.7 MB) cannot fit — keep using [B]TWRP[/B] on the recovery partition.
[*][B]Untested / Not Yet Verified:[/B] MHL/HDMI video output, Wi-Fi Direct / Miracast screen casting, and GApps (this build is pure LineageOS without Google Apps; if you try MindTheGapps/BiTGApps, make sure it is an `arm` 32-bit Android 17 package and fits within `/system`).
[/LIST]

[HR][/HR]

[SIZE=5][B]Installation Instructions[/B][/SIZE]
[B]Prerequisites:[/B]
[LIST]
[*]Samsung Galaxy Note 10.1 2014 Edition Wi-Fi ([B]SM-P600 / n1awifi ONLY[/B] — do NOT flash on LTE P605 or 3G P601!).
[*]Unlocked bootloader with [B]TWRP[/B] installed on `RECOVERY` (`mmcblk0p10`).
[*]Back up your data / EFS before flashing!
[/LIST]

[B]Easy Guided Installation (Recommended — Linux / macOS / WSL with ADB):[/B]
Download [B]`boot.img`[/B], [B]`system.img`[/B], and [B]`install-wizard.sh`[/B] from the GitHub Release into the same folder, connect your SM-P600 via USB, and run:
[CODE]
chmod +x install-wizard.sh
./install-wizard.sh
[/CODE]
The installer wizard verifies your device model (`n1awifi`) and SHA-256 checksums, reboots into TWRP, optionally wipes Data/Cache for a clean install (launching the [B]LineageOS Setup Wizard[/B] on first boot), flashes `boot.img` & `system.img`, runs `e2fsck`, clears the recovery BCB, and reboots into Android 17.

[B]Manual Flashing via TWRP + ADB:[/B]
[CODE]
# 1. Boot into TWRP recovery (Power + Volume Up + Home)
# 2. If coming from another ROM, Wipe -> Format Data / Factory Reset (boots cleanly into LineageOS Setup Wizard)
# 3. Flash boot.img to BOOT (mmcblk0p9) and system.img (Android sparse image) to SYSTEM (mmcblk0p20):

adb push boot.img /data/local/tmp/boot.img
adb shell "dd if=/data/local/tmp/boot.img of=/dev/block/mmcblk0p9 bs=4096 && rm /data/local/tmp/boot.img"

adb push system.img /data/local/tmp/system.img
adb shell "/sbin/simg2img /data/local/tmp/system.img /dev/block/mmcblk0p20 && rm /data/local/tmp/system.img && sync"

# 4. Verify ext4 integrity, finalize /metadata perms, and clear any pending recovery BCB:
adb shell "e2fsck -fn /dev/block/mmcblk0p20"
adb shell "mkdir -p /mnt/sys && mount -t ext4 -o rw /dev/block/mmcblk0p20 /mnt/sys && chmod 0771 /mnt/sys/metadata && rm -f /mnt/sys/system/vendor/etc/init/android.hardware.cas@1.2-service.rc && sync && umount /mnt/sys"
adb shell "dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync"

# 5. Reboot into Android 17 (LineageOS Setup Wizard launches on clean install)!
adb reboot
[/CODE]
[I](Alternatively, you can flash `boot.img` to `BOOT` via Heimdall/Odin and flash `system.img` to `SYSTEM` in TWRP's "Install Image" menu. Note: Beta 2 is a `userdebug` build with USB debugging enabled by default for easy logcat/troubleshooting — you can toggle USB debugging off in Developer Options after finishing Setup Wizard.)[/I]

[B]Downloads & Checksums (Beta 2):[/B]
[LIST]
[*][B]GitHub Release (Images + Installer Wizard):[/B] [URL]https://github.com/tillknuesting/p600-android17-port/releases/tag/v0.2-beta2[/URL]
[*][B]`boot.img` (5.8 MB):[/B] SHA-256 `8efdaca3d64b0600c321956f728aeb4fe87a53ede8c2910e4a1086e60a385b57`
[*][B]`system.img` (1.7 GB sparse, includes LineageOS Setup Wizard):[/B] SHA-256 `6186e254d6ceccc0546d356f4f42275f71b649a8248e2ce6a92a24669e0b88fe`
[/LIST]

[HR][/HR]

[SIZE=5][B]Changelog[/B][/SIZE]
[B]Beta 2 (2026-12-01):[/B]
[LIST]
[*]Fixed dual-band 2.4 GHz + 5 GHz Wi-Fi scanning, `Nl80211Native` pre-firmware wiphy caching, `ServiceWifiResources` 5 GHz config, and kernel 3.4 `RTM_NEWADDR`/`IFA_FLAGS` DHCP provisioning.
[*]Fixed browser / active-TCP soft-reboot crash caused by unguarded eBPF map lookups in `BpfNetMapsUtils` & `BpfNetMaps` when kernel 3.4 lacks `__NR_bpf`.
[*]Restored stereo speaker playback by bypassing uninitialized Wolfson `WM5102` `EQ1`/`EQ2` blocks in `mixer_paths_0.xml`.
[*]Fixed squished camera video preview via aspect-preserving center-crop in `ExynosAidlCameraProvider`.
[*]Fixed immediate video recording abort & missing gallery videos (disabled broken legacy `OMX.Exynos.*.Encoder` in `media_codecs.xml` while preserving hardware MFC decoders, and copied Codec2 linear encoder outputs out of `VM_PFNMAP` ION buffers in `libsfplugin_ccodec.so`).
[*]Added low-battery / low-voltage sag guard with hysteresis in `ExynosThermalHAL` to prevent low-battery app-switch blackouts.
[*]Added true [B]Never[/B] screen timeout option (Picture Frame mode) in Settings → Display → Screen timeout & `PowerManagerService`.
[*]Permanently baked `/metadata`, `android.hardware.health@2.0-impl-2.1.so`, and Codec2 ION safety properties into the single-flash `system.img`.
[/LIST]

[B]Beta 1 (2026-12-01):[/B]
[LIST]
[*]First self-contained single-flash Android 17 / LineageOS 24.0 build with `BOARD_EXT4_SHARE_DUP_BLOCKS := false`.
[*]Added custom AIDL V2 Vibrator HAL (`max77803_haptic`), Codec2 + Exynos MFC v6 hardware OMX codecs, S-Pen Direct Mode + multi-layer palm rejection, AIDL V1 IR Blaster HAL, AIDL V1 Camera Provider, AIDL V3 Thermal/SIOP HAL, AIDL V2 Lights HAL, 60 Hz HWC overlays, Bluetooth, GPS, and kernel 3.4 bionic/init/SELinux compatibility layer.
[/LIST]

[HR][/HR]

[SIZE=5][B]Sources, ROM Information & Credits[/B][/SIZE]
[LIST]
[*][B]Android Version:[/B] 17 (LineageOS 24.0, `CP2A.260605.016`)
[*][B]Kernel Version:[/B] Linux 3.4.113 (`3.4.113-gde0cdcf1-dirty`, prebuilt from LineageOS 20 for `n1awifi`)
[*][B]ROM Status:[/B] Beta 2 (Unofficial)
[*][B]Port Documentation, Patches & Build Notes:[/B] [URL]https://github.com/tillknuesting/p600-android17-port[/URL]
[*][B]Base Device / Kernel Trees (GPLv2):[/B] LineageOS / Samsung Exynos 5420 (`universal5420-common`, `n1a-common`, `n1awifi`, `android_kernel_samsung_exynos5420`)
[*][B]Credits:[/B] The LineageOS team, all original Exynos 5420 / SM-P600 maintainers (especially the LineageOS 18.1–20 bring-up contributors), and the XDA Note 10.1 2014 community.
[/LIST]
```
