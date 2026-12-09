# Samsung SM-P600 (`n1awifi`) — Android 17 (LineageOS 24.0) Port

Port of **LineageOS 24.0 / Android 17 (`CP2A.260605.016`)** to the 2013 Samsung Galaxy Note 10.1 (2014 Edition) Wi-Fi, **SM-P600** (`n1awifi`, Exynos 5420, ARMv7 32-bit only, Mali-T628 MP6, 3 GB RAM, 2560×1600 eDP panel, Linux kernel `3.4.113`).

> **Status: BETA 3 — BOOTS CLEANLY & HARDWARE-VERIFIED ON DEVICE!**
> Cold boots to full Android 17 / LineageOS 24.0 UI in ~40–50 s with **0 crashes**, native **60.00 Hz** Exynos 5420 HWC overlays, **dual-band 2.4 + 5 GHz Wi-Fi** (full IPv4/IPv6 internet, web browsing, and **race-free Private DNS STRICT DoT/DoH**), **Bluetooth**, **GPS/GNSS**, **S-Pen Direct Mode + multi-layer palm rejection**, **Rear (8 MP) + Front (2 MP) cameras with working exposure compensation/settings, Flash/Torch, & continuous H.264/AAC video recording**, **Wolfson WM5102 stereo speakers (source-built PCM0 HAL + complete mixer reset paths), mic, and Twelve + AudioFX auto-attach**, **Vibrator/Haptics (AIDL V2)**, **IR Blaster (AIDL V1)**, **Thermal/SIOP + low-battery voltage-sag guard (AIDL V3)**, **Brightness/Auto-Brightness (AIDL V2)**, **"Never" Screen Timeout (Picture Frame mode)**, and **13 sensors**.
>
> **Download Beta 3 (TWRP-flashable `.zip` or raw `boot.img` + `system.img`):** [Releases → `v0.3-beta3`](https://github.com/tillknuesting/p600-android17-port/releases/tag/v0.3-beta3)

## Screenshots (Captured Live on SM-P600 @ 2560×1600)

| Android 17 / LineageOS 24.0 on Kernel 3.4.113 | Jelly Browser over 5 GHz Wi-Fi |
|---|---|
| ![About Tablet Android 17 Kernel 3.4.113](screenshots/01-android17-about-kernel.png) | ![Jelly Browser Wikipedia](screenshots/04-browser-wikipedia.png) |

| Home Screen (2560×1600) | App Drawer |
|---|---|
| ![Home Screen](screenshots/02-home-screen.png) | ![App Drawer](screenshots/03-app-drawer.png) |

| "Never" Screen Timeout (Picture Frame Mode) | |
|---|---|
| ![Never Screen Timeout](screenshots/05-screen-timeout-never.png) | |

## Key Documents

- **[TASKS.md](TASKS.md)** — Implementation backlog for Neon: all open tasks from the Muse smoothness + camera reviews (and HAL review), sequenced with dependencies, build types, and acceptance criteria. Start here to implement.
- **[XDA_POST.md](XDA_POST.md)** — Ready-to-post XDA Developers forum release thread (what works, limitations, installation instructions, changelog).
- **[DEV_NOTES.md](DEV_NOTES.md)** — Practical development notes, hands-free TWRP iteration tricks, surgical hot-push workflows, USB ADB / kernel 3.4 rules, and remote debugging playbook.
- **[HAL_REVIEW.md](HAL_REVIEW.md)** — Bug review of the custom HALs (camera, thermal, vibrator, light, IR, gralloc, ExynosMPP, mixer paths) with severity-ranked findings for the next build.
- **[PATCHES_REVIEW.md](PATCHES_REVIEW.md)** — Bug review of the non-HAL port code (init patches, Codec2/InputFlinger, Connectivity/Wi-Fi/power Java patches, build config and flash scripts), incl. the stale-snapshot/diverged-tree reproducibility findings.
- **[SMOOTHNESS_REVIEW.md](SMOOTHNESS_REVIEW.md)** — Perceived-smoothness review (PowerHAL, frame pacing, thermal policy, ART, scheduling) with live-device evidence, verifier checklist, and acceptance tests for making the port feel faster.
- **[CAMERA_SETTINGS.md](CAMERA_SETTINGS.md)** — Camera exposure/settings fix (EV, WB, locks, AF, scenes, zoom, metering areas): built, live-verified on SM-P600, and shipped in Beta 3 (Fix #77).
- **[HANDOFF.md](HANDOFF.md)** — Complete technical status, golden image hashes, and bring-up history.
- **[FIXES.md](FIXES.md)** — Full chronological log of all 78 numbered fixes across bionic, init, SELinux, netlink/Wi-Fi, DNS/Connectivity, Audio/Twelve, Camera, Codec2/OMX, InputFlinger, and custom AIDL HALs.
- **[FUTURE_WORK.md](FUTURE_WORK.md)** — Mainline Linux 6.18 / 6.12 LTS kernel feasibility study for Exynos 5420 / SM-P600.
- **[OPERATIONS.md](OPERATIONS.md)** — Build/flash harness setup and workflow notes.

## Repository Contents

```text
XDA_POST.md         XDA Developers release post template (BBCode / Markdown)
DEV_NOTES.md        Hands-free TWRP flashing, debugging tricks, and kernel 3.4 port playbook
HANDOFF.md          Full technical handoff: current Beta 3 state, evidence, architecture
FIXES.md            All 78 numbered engineering fixes, grouped chronologically
FUTURE_WORK.md      Mainline kernel feasibility analysis
OPERATIONS.md       Build host & deployment workflow notes
patches/            Full AOSP-path snapshots of custom AIDL HALs & Beta 1–3 source fixes
device-tree/        Modified Samsung device-tree files
init-patches/       Modified AOSP init / cgroup / reboot / netbpfload files
hals/               Modified Samsung HAL files
vendor-build/       Patched vendor/lineage build rules
scripts/            Guided installer (`install-wizard.sh`), `flash-beta3.sh`, `flash-beta2.sh`, build & breadcrumb scripts
tools/              ARM assembly bring-up probes/stubs and boot.img helpers
```

## Hardware Quick Facts

| | |
|---|---|
| Device | Samsung Galaxy Note 10.1 (2014 Edition) Wi-Fi, **SM-P600** (`n1awifi`) |
| SoC | Exynos 5420 (4× Cortex-A15 + 4× Cortex-A7), **ARMv7 32-bit only** |
| GPU | Mali-T628 MP6 (Midgard) — OpenGL ES 3.1 (**no Vulkan**) |
| RAM / Display | 3 GB / 2560×1600 eDP @ **60.00 Hz** |
| Kernel | **3.4.113** (`3.4.113-gde0cdcf1-dirty`, prebuilt from LineageOS 20; no `__NR_bpf`, no `devtmpfs`, no `MADV_WIPEONFORK`) |
| Partitions | A-only, non-SAR, non-Treble, no dynamic partitions, HWC1/gralloc0 (`RECOVERY` is 8 MB → use TWRP) |
| Bootloader | Samsung S-Boot `P600XXSDRI1` (ignores `boot.img` kernel cmdline) |

## Known Limitations

- **SELinux Permissive** (required on kernel 3.4.113; `AVTAB_XPERMS_NLMSG` stripped in `libsepol`).
- **No Widevine DRM** (legacy HIDL Widevine 1.1 disabled; Clearkey AIDL DRM works).
- **32-bit ARMv7 & OpenGL ES 3.1 only** (SoC/GPU hardware limits; no Vulkan, no 64-bit apps).
- **Software video encoding (`c2.android.avc.encoder`)** (legacy `OMX.Exynos.*.Encoder` disabled; hardware Exynos MFC v6 decoders remain active for playback).
- **No eBPF traffic/firewall enforcement** (kernel 3.4 lacks `__NR_bpf`; BPF map lookups safely no-op).
- **Stock MindTheGapps 17.0.0-arm does not work out of the box** (two verified blockers: Android-9-based TWRP 3.5/3.7 leaves `ro.bionic.arch` empty so MindTheGapps' installer aborts, and MindTheGapps 17 packages Google Play Services inside an **EROFS** APEX `com.google.android.gmssystem.prodvic.apex` which Linux `3.4.113` has no driver to mount). **Recommended Google services alternative (live-verified on Beta 3):** install official [**microG**](https://github.com/microg/GmsCore/releases) (`com.google.android.gms` + `com.android.vending`) as regular user APKs + **Aurora Store** / **F-Droid** — LineageOS 24.0's built-in restricted signature spoofing passes `microG Self-Check` out of the box with zero root or `/system` edits and much lower RAM overhead on 3 GB RAM.
- *(Fixed in Beta 3: Private DNS STRICT DoT/DoH validation race, source-built PCM0 audio HAL + complete `mixer_paths_0.xml` reset paths, Twelve + AudioFX auto-attach, and Camera2→HAL1 exposure/settings bridge — see [FIXES.md](FIXES.md) #74–#77 and [HANDOFF.md §15](HANDOFF.md).)*

## License / Provenance

Contains documentation and modified AOSP/LineageOS/device-tree source files (Apache-2.0 / GPLv2 where applicable), kept here for reproducibility. No proprietary Samsung blobs are redistributed.
