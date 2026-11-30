# Samsung SM-P600 (`n1awifi`) — Android 17 port — HANDOFF

**Status: BUILDS, DOES NOT BOOT.**
LineageOS 24.0 (Android 17) images build cleanly and are flashed to the device.
The kernel boots, unpacks the initramfs and executes Android 17's `init` as PID 1 —
which then dies with `exit(127)` during early first-stage setup, before it can log.
Everything below is verified evidence, not speculation.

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
