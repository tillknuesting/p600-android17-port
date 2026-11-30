# AGENTS.md — take over this work

You are picking up a **partially successful** port: Android 17 **builds** for the Samsung SM-P600
but **does not boot**. Your job is to get it to boot, then to a usable system.

Read in this order:

1. **[HANDOFF.md](HANDOFF.md)** — full evidence chain, every change, techniques, ranked next steps
2. **[FIXES.md](FIXES.md)** — the 35 fixes by layer
3. this file — environment, access, ground rules

---

## 0. Definition of the next milestone

**M1 — `init` reaches second stage.** Concretely: Android 17's `init` gets past
`DoFirstStageMount()` and `execv("/system/bin/init")`, and `/proc/last_kmsg` (or the CACHE
breadcrumbs) shows marker `P7 reached second-stage exec`.

**M2 — adb shell.** `adb devices` shows a `device` (not `recovery`) running Android 17.

Do not attempt M2 work before M1 evidence exists.

---

## 1. Environments

### Build host (GCP)

| | |
|---|---|
| Project | `project-871c98ec-7457-43ff-a17` |
| Instance | `aosp-build`, zone `europe-west4-a` (currently **STOPPED**, disk retained) |
| User | `dsh` |
| Source | `~/android/lineage` (lineage-24.0) — `.repo/project-objects` deleted, **`repo` does not work** |
| Output | `~/android/lineage/out/target/product/n1awifi/{boot.img,system.img}` |
| SSH key | the operator's private key; public key must be present in instance metadata as `dsh:<pubkey>` |
| Toolchain | AOSP clang `prebuilts/clang/host/linux-x86/clang-r596125`; a PATH wrapper in `~/bin` strips `--rtlib=compiler-rt` |

The machine caps at **24 vCPU** (`CPUS_ALL_REGIONS` quota). A stopped instance still bills for its
400 GB disk (~$0.04/h).

Start it with:

```bash
gcloud compute instances start aosp-build --zone=europe-west4-a
```

### Device host (Raspberry Pi)

| | |
|---|---|
| Host | `pi@raspberrypi8c` (key-based SSH) |
| Tools | `adb`, `heimdall 2.1.0`, `simg2img`, `unzip` |
| Assets | `~/p600/` — see §4 |

The tablet is attached to the Pi by USB. All flashing/observation goes through it.

---

## 2. Ground rules (learned the hard way)

1. **TWRP must live in the RECOVERY partition.** Flashed into BOOT it receives no
   `androidboot.mode`/recovery flags and **adb never enumerates**.
2. **Android 13 is the safe state.** BOOT = the LOS 20 boot image (or TWRP), RECOVERY = TWRP.
   Keep a working path back at all times.
3. **The Samsung bootloader ignores the boot.img cmdline.** Anything that must reach the kernel
   has to be injected inside `init` (see fix 33) — or via a kernel rebuild.
4. **The BCB is not auto-cleared.** If a recovery boot crashes, `boot-recovery` stays set and the
   device keeps booting recovery. Clear it from TWRP:
   `dd if=/dev/zero of=/dev/block/bootdevice/by-name/OTA bs=4096 count=1`
5. **Reading logs:** `/proc/last_kmsg` holds the *previous* boot. Read it with
   `adb exec-out "dd if=/proc/last_kmsg bs=4096"` — plain `cat` returns nothing on this kernel.
6. **The recovery partition is 8 MB.** An Android 17 recovery image is ~13.7 MB. Build
   `bootimage`/`systemimage` only.
7. **`adb root` is disabled** in LineageOS settings → you cannot read block devices from Android 13.
   Use TWRP for privileged reads.
8. **`/data` gets poisoned** by Android 17 boot attempts; Android 13 then stalls at the boot
   animation with no `system_server`. Fix: TWRP `twrp wipe cache` + `twrp wipe data`
   (preserves `/data/media`), then boot (~105 s to `sys.boot_completed=1`).
9. **Never flash the A17 image to BOOT without a way back.** Preferred: A17 → RECOVERY,
   A13 → BOOT, trigger with `adb reboot recovery`.

---

## 3. Scripts

| Script | Purpose |
|---|---|
`scripts/build-images.sh` | build `bootimage systemimage` on the VM |
`scripts/read-breadcrumbs.sh` | read the CACHE breadcrumb slots from TWRP |
`scripts/restore-a13.sh` | flash Android 13 boot + TWRP + clear BCB via heimdall |
`tools/probe.S`, `tools/stub*.S` | the ARM assembly probes used to prove kernel/ramdisk/exec |

---

## 4. Assets on the Pi (`~/p600/`)

```
lineage-20.0-20250705-UNOFFICIAL-n1awifi.zip   Android 13 restore ROM (657 MB, block OTA)
twrp-n1awifi.img                               TWRP 3.7.0_9 (RECOVERY partition)
restore/boot.img                               Android 13 boot image
system.img / system.raw.img                    Android 17 system image (sparse / raw)
boot_*.img                                     experiment boot images
zeros.bin                                      BCB clearing payload
backups/{EFS,BOOT,PARAM}.img                   partition backups
userdata-backup2/                              18,970 files / 18 GB user-data backup
```

---

## 5. First three experiments (in order)

### E1 — prove `init`'s `main()` is entered at all

Ship a `/dev/portcache` **device node inside the ramdisk** (mknod'ed by the asm stub before
`execve`), then make the **first statement** of `FirstStageMain()` write a marker to it, before any
`mount()`. If that marker never appears, `init`'s `main()` is not being reached and the problem is
ELF/bionic-level, not Android logic. This is the single highest-value experiment.

### E2 — instrument `BlockDevInitializer`

`system/core/fs_mgr/block_dev_initializer.cpp`: log every `/sys/class/block` entry it enumerates and
every node/symlink it creates, into the CACHE channel. This shows whether the missing `by-name`
symlinks are the true cause.

### E3 — decide on the kernel

Either rebuild 3.4 with `CONFIG_DEVTMPFS=y` (note: A17 init mounts *tmpfs* on `/dev`, so this alone
is not sufficient), or add a small vendor shim that `mknod`s every fstab device by scanning
`/sys/class/block`, bypassing uevent coldboot.

---

## 6. Reporting

Record every experiment as: **hypothesis → exact change → observed evidence → conclusion**, and
append it to `HANDOFF.md` §6. Future agents depend on that chain more than on the code.
