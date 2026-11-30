# Samsung SM-P600 — Android 17 (LineageOS 24) port attempt

Port of **LineageOS 24.0 / Android 17** to the 2013 Samsung Galaxy Note 10.1 (2014),
**SM-P600** (`n1awifi`, Exynos 5420, ARMv7 32-bit only, kernel 3.4.113).

> **Status: BUILDS, DOES NOT BOOT.**
> `boot.img` and `system.img` build and flash; the kernel runs Android 17's `init`,
> which dies with `exit(127)` in first-stage setup on a kernel that has no `devtmpfs`.

Operating setup (machines, agent harnesses, credential locations): **[OPERATIONS.md](OPERATIONS.md)**

Read **[HANDOFF.md](HANDOFF.md)** first — it contains the full evidence chain, every change made,
the techniques that work on this hardware, and the ranked next steps.

## Repository contents

```
HANDOFF.md          full technical handoff: evidence, changes, next steps
OPERATIONS.md       how the work is driven: Pi host, Antigravity CLI, DeepSeek worker, credentials
FIXES.md            the 35 fixes as a numbered list, grouped by layer
device-tree/        modified device-tree files (copied verbatim from the build tree)
init-patches/       modified AOSP files (init, libprocessgroup, vold, netbpfload, cgroups.json)
hals/               modified Samsung HAL files (gralloc flags, includes, makefiles)
vendor-build/       patched vendor/lineage build task (build-manifest)
tools/              the ARM assembly probes/stubs and the boot.img repack scripts
```

## Why it is interesting

Both frontier models consulted at the start rated this <1–10% (Android 15 being the realistic
ceiling for a 3.4 kernel). In practice:

* `breakfast n1awifi` accepted Android 17 with the 2021-era device tree on the first try
* ~110,000 build tasks compiled with **zero framework-level incompatibility** — every failure was
  stale metadata, a pruned Samsung constant, or missing kernel headers
* `boot.img` (6.0 MB) and `system.img` (2.4 GB, exactly filling the SYSTEM partition) were produced
* a hand-written 1 KB ARM assembly `/init` proved the kernel boots, unpacks the ramdisk, executes
  our code and can write to raw block devices

The remaining blocker is narrow and documented.

## Hardware quick facts

| | |
|---|---|
| SoC | Exynos 5420, 4×A15 + 4×A7, **ARMv7 32-bit only** |
| GPU | Mali-T628 MP6 — GLES 3.1, **no Vulkan ever** |
| RAM / screen | 3 GB / 2560×1600 |
| Kernel | 3.4.113 (prebuilt from LineageOS 20; no `bpf`, no `devtmpfs`, no `renameat2`…) |
| Partitions | A-only, non-SAR, non-Treble, no dynamic partitions, HWC1/gralloc0 |
| Bootloader | S-Boot `P600XXSDRI1`; **ignores the boot.img cmdline** |

## License / provenance

Contains modified AOSP/LineageOS files (Apache-2.0) and modified Samsung device-tree files,
kept here purely to make the work reproducible. The device is a personal tablet; no proprietary
blobs are redistributed.
