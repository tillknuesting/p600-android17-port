# The 35 fixes, by layer

Ordered as they were hit. Each entry: **symptom → fix**. Files are in this repo where applicable.

## A. Source sync / repo metadata (5)

1. **`HTTP 429` from googlesource during `repo sync`** → re-sync later; 171/1414 projects ended up
   missing and were cloned individually at tag `android-17.0.0_r1`.
2. **`hooks is different`** after in-place `repo init` upgrade → wiped the tree and synced fresh.
3. **`AndroidLintCheckerTestDefaults` undefined** → cloned `tools/lint_checks`.
4. **`.repo/project-objects` deleted to reclaim 247 GB** → `repo` (all commands) permanently dead.
5. **`build-manifest.xml` target crashed** because it runs `repo manifest -r` →
   `vendor/lineage/build/tasks/build-manifest_xml.mk` patched to emit a static manifest
   (`vendor-build/build-manifest_xml.mk`).

## B. Soong / Kati configuration (9)

6. **`vendor.lineage.livedisplay@2.0` undefined** → disabled the HIDL livedisplay HAL.
7. **`libpixelusb-aidl` / `libpixelstats` undefined** → disabled `hardware/samsung/{aidl,hidl}`
   sub-trees (they clash with `hardware/google/pixel` namespaces).
8. **`android.hardware.health@2.1-impl` missing system variant** → removed the system variant
   (module is vendor/recovery-only).
9. **`device_framework_matrix.xml` missing** → repointed `DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE`
   to the device-local file.
10. **9 non-existent `PRODUCT_PACKAGES`** (`InProcessNetworkStack`, `wifi@1.0-service.legacy`,
    `libbt-vendor`, light/memtrack/touch HAL services) → deleted.
11. **`Key "PRODUCT_NAME" isn't a valid prop override`** → removed `PRODUCT_NAME` and the whole
    `PRODUCT_BUILD_PROP_OVERRIDES` block from `lineage_n1awifi.mk`.
12. **`PRIVATE_BUILD_DESC` not a valid prop override** → same block removal.
13. **duplicate `ro.debuggable=0`** → removed the manual `ro.debuggable=1` from `system_prop.mk`.
14. **VNDK removed in Android 15** → removed `TARGET_VNDK_USE_CORE_VARIANT` and the
    `prebuilts/vndk/v29/...libprotobuf-cpp-lite.so → libprotobuf-cpp-lite-v29.so` copy.

## C. SELinux policy (4)

15. **duplicate `zram_data_file`** → removed the second definition (`common/public/file.te`).
16. **unknown type `fsverity_init`** (domain removed upstream) → removed `private/fsverity_init.te`.
17. **7 undefined `hal_lineage_*` attributes** → removed the `.te` files for
    `hal_lineage_{fastcharge,health,powershare,touch}_default`.
18. **`vendor/file_contexts`** → stripped the 3 HAL label lines for those services.

## D. Kernel / headers (3)

19. **in-tree 3.4 kernel won't build** (`gcc` not found → `--rtlib=compiler-rt` unsupported →
    `cannot execute 'as'` → no `olddefconfig` → `compiler-gcc13.h` missing → `-Werror=attributes`
    → `.err` assembly) → **abandoned; prebuilt `zImage` from the LOS 20 ROM** via
    `TARGET_PREBUILT_KERNEL`.
20. **kernel headers never exported** (the in-tree build used to do it) → ran
    `headers_install` into `KERNEL_OBJ/usr`.
21. **kernel 3.4 `asm/signal.h` + `linux/signal.h` + `asm/siginfo.h` shadow bionic**
    (`struct sigaction` redefinition) → deleted those three from the exported header set.

## E. First C/C++ compilation (6)

22. **`GRALLOC_USAGE_PRIVATE_NONSECURE` / `GRALLOC_USAGE_NOZEROED` undeclared** (Samsung-private
    flags, dropped from modern `gralloc.h`) → defined as `GRALLOC_USAGE_PRIVATE_0/1`
    across 7 files.
23. **`GRALLOC_USAGE_PROTECTED_DPB` undeclared** → `GRALLOC_USAGE_PRIVATE_2`.
24. **`GRALLOC_USAGE_PHYSICALLY_LINEAR` / `VIDEO_EXT` / `CAMERA_RESERVED` undeclared** →
    defined as `0` (private bit slots exhausted; the features are non-functional anyway).
25. **`linux/videodev2_exynos_media.h` not found** in `libvideocodec` → the added include had
    landed inside a false `ifeq (BOARD_USE_KHRONOS_OMX_HEADER)` block; moved to the
    unconditional `LOCAL_C_INCLUDES` using `$(TOP)/out/.../KERNEL_OBJ/usr/include`.
26. **`timeOffsetArg` unused** (`-Werror`) — fallout from the 5420 vold patch that commented out
    its only use → `(void)timeOffsetArg;`.
27. **`unreachable-code-loop-increment`** in `libfimg4x` (`-Werror`) → per-module
    `-Wno-unreachable-code-loop-increment` across seven `samsung_slsi` makefiles.

## F. Product / HAL wiring (2)

28. **`telephony/ril.h` not found** in the audio HAL → applied the intent of the failed
    `5420-hardware-samsung-include-ril.diff`: `hardware/ril/include` added to the audio module and
    to `libsecril-client` (plus `LOCAL_VENDOR_MODULE := true`).
29. **malformed `device_framework_matrix.xml`** (a `<hal>` opened before a comment with its closing
    tag inside it — invalid XML, never validated because 21.0 pointed at a different file) →
    replaced with a valid **empty** matrix.

## G. Boot-path patches (6, the interesting ones)

30. **`system/core/init/selinux.cpp`** — `IsEnforcing()` forced to `return false;`
    (the Samsung bootloader's `androidboot.selinux=enforcing` overrides any cmdline we ship).
31. **`netbpfload.rc`** — removed `reboot_on_failure` (no `__NR_bpf` on this kernel → an immediate
    reboot loop before adbd could ever start).
32. **`libprocessgroup/profiles/cgroups.json`** — removed the `Cgroups2` block (kernel 3.4 has no
    cgroup v2; `init` would abort in `CgroupSetup()`).
33. **`system/core/init/first_stage_init.cpp`** — injected
    `androidboot.boot_devices=dw_mmc.0` into the cmdline string (the bootloader ignores the
    boot.img cmdline, so it is done in code) and `mknod`ed the SYSTEM node manually.
34. **`system/core/init/first_stage_init.cpp`** — CACHE breadcrumbs (`PortMark`, `PortKmsg` with
    `<0>` EMERG priority, mirrored into `mmcblk0p19` at 64-byte slots) plus
    `PortKmsg` also mirroring to CACHE.
35. **`system/core/init/reboot_utils.cpp`** — `InitFatalReboot()` reboots into `recovery` so a
    fatal init can be inspected without a hardware key combo.
36. **`build.prop` post-processing** — the shipped image had `ro.debuggable=0` (our own duplicate-
    prop removal) so adb would never come up; patched to `ro.debuggable=1` + `ro.adb.secure=0`.

> (Numbering runs to 36; several entries cover more than one file, hence "35 fixes".)
