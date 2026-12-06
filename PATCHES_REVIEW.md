# Patches Review — SM-P600 Android 17 Port, Non-HAL Code (2026-12-03)

Companion to [HAL_REVIEW.md](HAL_REVIEW.md). Covers `init-patches/`, the framework/module
snapshots in `patches/frameworks|packages`, device/build configuration
(`device-tree/` + `patches/device/…`), and `scripts/`. Method: port hunks located via
FIXES.md + `[PORT]` markers (large files are mostly pristine upstream), each finding
re-read at the cited lines in a second pass; statuses at the end (Appendix). No code was
changed by this review.

## Read first — two repo-wide meta-findings

**M-1 (Critical for reproducibility) `init-patches/` snapshots are stale vs the shipped
source.** FIXES #37/#43/#49 say the `/dev/portcache` breadcrumb writes were *removed* and
#64 says the fatal-reboot target became `"recovery"`, but the snapshots still contain the
opposite (21 `PortMark/PortKmsg/portcache` references in `first_stage_init.cpp`,
`RebootSystem(..., "")` in `reboot_utils.cpp`). Rebuilding from `init-patches/` reintroduces
bugs N1/N2 below that were already diagnosed and fixed on the VM.

**M-2 (Critical for reproducibility) `device-tree/` is frozen at the “builds, does not boot”
state, but HANDOFF §4 tells builders to copy it.** `patches/device/samsung/…` carries the
Beta 2 fixes; building from `device-tree/` silently loses, among others:
`BOARD_EXT4_SHARE_DUP_BLOCKS := false` (without it kernel 3.4 corrupts `/system` on R/W
mounts — the zeroed-`libcodec2.so` incident), legacy gralloc/ION + BT Soong config,
`metadata` root folder, `debug.stagefright.ccodec=4` (device-tree still has `=0` +
`legacyencoder=true` → empty MediaCodecList), the Codec2 ION safety props, all custom HAL
packages (`device-tree` still sets `PRODUCT_NO_CAMERA := true`), and APEX/UFFD flags.
Neither tree is complete alone (`lineage_n1awifi.mk`, `fstab`, framework matrix exist only
in `device-tree/`). **Fix: delete or regenerate `device-tree/` from `patches/` and name one
authoritative tree in HANDOFF §4.** Live cross-check: `diff` of the three duplicated files
confirms every divergence above.

---

## Init / boot (`init-patches/`)

Intentional, documented tradeoffs (not counted as bugs): forced SELinux permissive
(`selinux.cpp:115` — policy still loads FATAL-on-failure, labels preserved), `Cgroups2`
removal (no v2 in 3.4), `reboot_on_failure` removal (no `__NR_bpf`), in-code
`boot_devices` injection (bootloader ignores cmdline).

- **N1 (High, in snapshot) Breadcrumb raw-CACHE writes corrupt ext4 and leak a block fd**
  (`first_stage_init.cpp:345-389,687`): `PortMark/PortKmsg` keep `O_WRONLY` fds on
  `makedev(259,11)` (CACHE) with **no `O_CLOEXEC`, never closed**; slots ≥32 write at offset
  2048+ = ext4 group descriptors (this broke `mount_all` historically); fds survive
  `execv("/system/bin/init")` into every daemon. Delete the whole block per FIXES #49.
- **N2 (High, in snapshot) `InitFatalReboot` dead code + wrong target**
  (`reboot_utils.cpp:147-181`): first statement `RebootSystem(ANDROID_RB_RESTART2, "")` is
  `noreturn`, so backtrace/panic-target machinery below is unreachable (zero crash
  diagnostics); `""` boots normal BOOT — correct only for the old A17-in-RECOVERY test
  layout, a hard bootloop in the Beta layout (A17 in BOOT, TWRP in RECOVERY). Delete the
  line; default the target to `"recovery"`.
- **N3 (High as written) `wait_for_prop bpf.progs_loaded 1` hang depends on out-of-snapshot
  bypass** (`netbpfload.rc:47-68`): the snapshot's service is `/system/bin/false` (sets no
  property) and the file itself notes the real service is overridden by the APEX `.rc`.
  Beta 2 boots only because something else satisfies the wait (the `bpf.progs_loaded=1`
  default prop — see C4). Document/encode the bypass in the active trigger, or drop the
  wait on BPF-less kernels; while hung, `kptr_restrict` also stays at 1.
- **N4 (Medium) Brittle cmdline/partition assumptions** (`first_stage_init.cpp:435,463`):
  ` androidboot.boot_devices=dw_mmc.0` appended after `/proc/cmdline`'s trailing newline,
  appended unconditionally (could shadow a real value); raw `makedev(259,11/12)` with no
  partition-identity check; the single manual SYSTEM node is largely redundant since
  `BlockDevInitializer` works (HANDOFF E2). Trim + append-if-absent; verify via sysfs.
- **N5 (Medium) Breadcrumb robustness** (goes away with N1): all I/O unchecked, unbounded
  `slot` marches deeper into ext4 metadata per error, `fsync`+`O_SYNC` double-sync with no
  timeout (wedged eMMC hangs first stage), side effects run before the deferred fatal check,
  and the “P7 reached second-stage” marker is written *before* `execv` (false positive).
- **N6 (Medium) Permanent `printk` console level 8** (`util.cpp:668-683`): never restored —
  whole-boot console spew, RAM-console eviction of early messages, kernel pointers in
  `last_kmsg`, amplified by permissive-SELinux AVC logging. Gate on debuggable / restore
  after second stage.
- **N7 (Medium) SELinux helpers swallow errors** (`selinux.cpp:114-120,433-442`): unreachable
  code after forced `return false`, no log, bypasses `ALLOW_PERMISSIVE_SELINUX` even on user
  builds; `security_getenforce()==-1` (broken selinuxfs) reads as “permissive” and boots
  unnoticed instead of FATAL.
- **N8 (Medium) `cgroups.json` brittle/incomplete**: correct for 3.4 today (cpu/cpuacct/
  freezer v1) but nothing marked `Optional` (any kernel-config delta aborts init), and with
  `Cgroups2` gone there is no memory controller while A17 `task_profiles.json` (not in repo)
  references v2 paths — audit whether all profile failures stay non-fatal.
- **N9 (Medium, upstream-elevated) fork/exec helper child returns instead of `_exit`**
  (`util.cpp:799-806`): on `execv` failure a second copy of init keeps running caller code;
  parent waits with no timeout (a hung `secilc` fallback hangs boot). `_exit(127)` + watchdog.
- **N10 (Low-Medium, inherited) VFAT `time_offset` dropped unvalidated** (`Vfat.cpp:154-176`):
  dead compute block; without the option, 3.4 vfat falls back to UTC for SD timestamps.
  Whether 3.4 actually rejects `time_offset` was never re-tested — test it, then restore or
  delete with evidence.
- **N-Lows (mostly upstream):** `DecodeUid("")` → uid 0; `CreateSocket` leaks sockcreatecon
  on failure; `RebootSystem` fail-open capable-check → abort/reboot loop + no `sync()` on
  fatal path; unchecked `/dev/kmsg` dup; `ParseMountAll` size underflow (unreachable).
- *Verified correct:* mount/exec ordering and panic-handler gating; SELinux policy
  hash/load/restorecon upstream logic intact; `ReadFile/WriteFile` hardening
  (O_NOFOLLOW, w-w rejection, 0600); VFAT mount flags + read-only retry; `cgroups.json`
  valid JSON with upstream modes/ownership.

---

## Media / Input native patches

### Codec2 — `CCodecBuffers.cpp` (port hunk `:1603-1623` only)

- **C1 (Medium) Unbounded unpooled per-frame heap allocation** (`:1612`):
  `new LocalLinearBuffer(mFormat, new ABuffer(linearSize))` with codec-controlled size, no
  cap (siblings cap at `kMaxLinearBufferSize`/66 MB); `-fno-exceptions` ⇒ OOM aborts
  mediaswcodec instead of failing the codec; exact-size alloc/free + memcpy per frame for
  *all* linear outputs (trivial at AAC/H.264-encode sizes, a cliff for uncompressed linear
  frames). Fix: cap + null/`canCopy` checks; consider pool-backed reuse.
- **C2 (Medium) Silent fallback reintroduces the EFAULT being fixed** (`:1613-1618`): on
  `copy()` failure it falls through to the `VM_PFNMAP` buffer with no log — the failure
  resurfaces in apps as `IOException: Bad address`, undiagnosable from codec logs.
  Fix: `ALOGE` with size/format; consider failing the frame on this kernel.
- **C3 (Low) C2Buffer identity/infos dropped**: `asC2Buffer()==nullptr` makes render-path
  return `INVALID_OPERATION` where upstream proceeded; encode path (the intended use) is
  safe. Documented, no change needed unless a linear-render client appears.
- *Verified correct:* size/offset math cannot overflow (`view.capacity()==block.size()`,
  re-checked before memcpy); no leak/double-release on either path; `submit()` exactly once;
  graphic (zero-copy playback) path untouched.

### InputFlinger — S-Pen / palm rejection (Fix #61)

- **I1 (High) Patch set incomplete in repo**: FIXES #61's headline files
  `PreferStylusOverTouchBlocker.{h,cpp}` and `MultiTouchMotionAccumulator.h` are **absent**
  from `patches/` (verified: find returns 0), yet the shipped `.cpp` uses undeclared
  `mAbsMtPalm` (`MultiTouchMotionAccumulator.cpp:161`). Rebuilding from `patches/` either
  fails to compile or silently yields upstream blocker semantics (no hover-move engagement,
  no 350 ms cooldown; `persist.sys.spen.palm_cooldown_ms=350` then consumed by nothing).
  Also confirm `bool mAbsMtPalm = false;` in the missing header, else slots start
  indeterminate. Fix: add all three files.
- **I2 (High) Per-event property bypass corrupts blocker state → permanently dead touch**
  (`UnwantedInteractionBlocker.cpp:358-362`): with `persist.sys.spen.palm_reject=false`,
  events skip `mPreferStylusOverTouchBlocker` entirely, so its state (`mActiveStyli` etc.)
  is never updated. Stylus DOWN (blocker on) → toggle off → stylus UP (bypassed) → toggle
  on ⇒ blocker believes a stylus is forever active and suppresses all touch; mid-gesture
  toggles also forward MOVE/UP for already-cancelled gestures. Fix: read the property once
  at construction, or reset blocker state + cancel gestures on transitions — never bypass a
  stateful blocker per-event.
- **I3 (Medium-High) Palm not latched** (`MultiTouchMotionAccumulator.cpp:223`):
  `mAbsMtPalm = (value != 0)` — if the driver clears `ABS_MT_PALM` mid-contact under the
  same tracking id, an already-cancelled palm resurrects as a new finger DOWN (ghost tap),
  violating the blocker's own “never unsuppress” invariant. Fix: latch true until
  tracking-id −1.
- **I4 (Medium) Palm lost across reset/resync** (`:93`): `syncSlots()` axis list omits
  `0x3e` (`ABS_MT_PALM_SEC`), so after suspend/resume/reader reset a held palm returns as
  FINGER for the rest of the contact.
- **I5/I6/I7 (Low):** property read + string alloc on every motion event under lock
  (latency-critical ink path — cache it, see I2); palm checked before pen tool type
  (`:160`, a stray 0x3e from the Wacom driver would kill the pen); `resolution ?: 12`
  fallback is right for X/Y but arbitrary for touch-major/minor (neural model currently off).
- *Verified correct:* slot bounds guard untouched; palm-at-down/mid-contact cancellation via
  upstream mapper; palm cleared on tracking-id −1; hoisting
  `notifyInputDevicesChanged()` above the palm-rejection early-return correctly fixes stale
  blocker state; forcing stylus-over-touch under multi-device input is an intended tradeoff.

---

## Framework / module Java patches

Cross-cutting: **no kernel-version gating and no logging anywhere** — every workaround is
unconditional and silent, so these snapshots built for a ≥4.9 kernel would keep the BPF
fail-open and DHCP fallback and mask real failures. Add one BPF/kernel check + a one-time
`Log.wtf`, keep upstream throwing behaviour on supported kernels.

### `BpfNetMapsUtils.java` / `BpfNetMaps.java` (eBPF-less firewall)

- **B1 (High, security semantics) Fail-open firewall** (`BpfNetMapsUtils:217,244,272-281,377`):
  missing map ⇒ chain disabled / `FIREWALL_RULE_ALLOW` / `BLOCKED_REASON_NONE` / Data Saver
  off. Inconsistent on its own terms (missing *entry* on an allowlist chain = DENY, missing
  *map* = ALLOW) and converts any real map-open failure into “no restrictions” while
  ConnectivityService believes enforcement exists. On this device there is **no UID
  firewall at all** — document that plainly; gate fail-open on explicit BPF-unsupported.
- **B2 (High, robustness) Guards cover only the sites that crashed** (`BpfNetMaps.java`):
  unguarded `synchronized(sUidOwnerMap)` (`:1014,1046,1148,1216`), `setNetPermForUids`,
  `setDataSaverEnabled:2105`, stats pull catching only `ErrnoException`, dumpsys lambdas
  dereferencing `.val` — works today only because FakeBpfMap objects are non-null returning
  null values. One entry-point gate beats per-dereference guards.
- **B3 (High) Silent no-op writers + config clobber** (`setChildChain:1089-1093`): null map →
  return (callers see success, nothing enforced); missing config entry synthesized as `0`
  then written back, destroying the seeded default and all other chain bits (upstream's loud
  NDE was safer). With per-process fake maps, writer/reader state also diverges.
- **B4 (Medium)** missing config entry in `getUidNetworkingBlockedReasons` early-returns NONE,
  discarding metered (`PENALTY_BOX`) restrictions computed later (`:279-321`);
  `swapActiveStatsMap` null-return silently freezes data-usage accounting.
  The three null-checked `…unavailable` dump methods are the model to copy.

### `IpClient.java` / `RtNetlinkAddressMessage.java` (DHCP on 3.4)

- **P1 (Medium) Fallback loses lease lifetimes, silently** (`IpClient:3963-3972`): the netlink
  path exists to set `ifa_cacheinfo` lifetimes; the `setIPv4Address` ioctl fallback installs
  an infinite-lifetime address, and `success = nlOk || fallback` logs nothing about which ran.
  Stale-address correctness now rests entirely on DhcpClient renew/clear. Log/meter it.
- **P2 (Medium) Fallback triggers on *any* netlink failure**: bare-boolean result means
  transient `ENODEV`/iface-down also falls back, can “succeed”, and DHCP goes bound with an
  unusable config instead of failing provisioning. Propagate errno; fall back only on
  `EINVAL`/old kernels.
- **P3 (Medium) RtNetlink fix is half-done; IPv6-PD still broken**: parse side correctly makes
  `IFA_FLAGS` optional (`RtNetlinkAddressMessage:131-141` — verified good), but `pack()` still
  always emits `IFA_FLAGS` + `NLM_F_REPLACE` without CREATE, so every other `RTM_NEWADDR`
  caller (incl. DHCPv6-PD at `IpClient:3748-3766`, flags `0x100|0x200` nonexistent on 3.4)
  still gets `-EINVAL` with no fallback. Put the workaround in the message builder
  (low byte → `ifaddrmsg.flags`, omit `IFA_FLAGS`, add `NLM_F_CREATE`) or declare PD
  unsupported.
- **P-Low:** high flag bits (`MANAGETEMPADDR`/`NOPREFIXROUTE`) always read false on 3.4 —
  mostly moot, silently degrades tempaddr deletion ordering.

### Wi-Fi (`Nl80211Native.java` / `Nl80211Utils.java`)

- **W1 (Medium) Wiphy-ordering fix is client-mode only**: `setupInterfaceForSoftApMode`
  (`:1175-1188`) still reads wiphy with no interface-up/cache-clear; a SoftAP-first boot (or
  other `getWiphyInfo` callers) can re-cache the pre-firmware dummy wiphy.
- **W2 (Medium) Failure exits leak an up interface** (`:997-1033`): `setInterfaceUp` failure
  swallowed, caches cleared unconditionally, no firmware-readiness poll/retry (a slow load
  re-caches dummy info “successfully” for the interface lifetime); later failures return
  false leaving `wlan0` UP unowned, and early events before callback registration are lost.
  Fix: `setInterfaceDown` on failure exits; optional band sanity-check + one retry.
- **W3 (Medium) Non-zero scan flags remain a 3.4 landmine**: the zero-flag omission
  (`Nl80211Utils:2639`) is correct, but assembled flags include non-feature-gated
  `COLOCATED_6GHZ` (`Nl80211Native:1364`); unknown bits → `EINVAL` → all scans fail with no
  retry. Fix: retry once with flags=0 on `EINVAL` (also covers PNO).
- **W-Low:** `clearWiphyInfoCaches` clears all wiphys; plain unsynchronized maps (pre-existing
  weakness, slightly widened).

### “Never” screen timeout (`PowerManagerService.java`, Settings controller)

- **S1 (Medium) Two undocumented overrides still sleep/dream the device**:
  `isAttentiveTimeoutExpired` (`:3552`) wins over picture-frame mode on any build with
  `config_attentiveTimeout`, and `userInactiveOverride` (`:3530`) converts BRIGHT→DREAM.
  Document or exempt. *Verified good:* admin/WM/attentive min-clamp happens **before** the
  `MAX_VALUE` equality check, so “Never” cannot defeat a device-admin maximum, and manual
  power-button sleep is unaffected.
- **S2 (Low)** residual `MAX_VALUE` (≈24.8 days) arithmetic in metrics/profile timeouts
  (harmless, all `long`); the sentinel is a magic value duplicated across PMS + Settings +
  overlay with no shared constant; Settings summary drops the “After …” prefix wrongly when
  an admin cap makes the description a finite entry (`ScreenTimeoutPreferenceController:110`),
  and the overlay replaces the whole upstream array with hard-coded English.

---

## Build / device config & scripts

- **D1 (Critical, see M-2)** Two diverged config trees; docs point at the stale one.
  Until collapsed to one tree, treat `patches/device/…` as authoritative and
  `device-tree/` as historical — except `lineage_n1awifi.mk`, `fstab.universal5420`, and
  `device_framework_matrix.xml`, which currently exist *only* in `device-tree/`.
- **D2 (High) Bring-up ADB left on** (`system_prop.mk:17-20`, both trees):
  `persist.service.adb.enable=1` + `persist.sys.usb.config=adb` as defaults; combined with
  the shipped `WITH_ADB_INSECURE`/`ro.adb.secure=0` build flags (live-verified:
  `ro.adb.secure=0`, SELinux Permissive) any plugged-in host gets unauthenticated
  root-capable ADB. Those flags are in **no** `.mk` in this repo, so a repo rebuild also
  silently differs from Beta 2. Gate to eng/userdebug or remove for release.
- **D3 (Medium) SELinux/codec relaxations baked in**: `SELINUX_IGNORE_NEVERALLOWS := true`
  (hides future policy violations at build time) and `media.stagefright.less-secure=true`
  (relaxes codec isolation) — both undocumented in README's limitations.
- **D4 (Medium) Two props never set** (`system_prop.mk:66`, both trees):
  `ro.surface_flinger.running_without_sync_framework = true` — spaces around `=` make it
  three make tokens, not a `key=value`. Verified verbatim in both copies. Remove spaces.
- **D5 (Medium) Dead/duplicated compatibility-matrix wiring**
  (`BoardConfigCommon.mk:53` then `:92`): `DEVICE_MATRIX_FILE` assigned twice — the Samsung
  matrix is dead, a Qualcomm CAF matrix wins on Exynos; the n1a-common framework-matrix
  `:=` (not `+=`) wipes the common matrices and points at a path absent from `patches/`.
- **D6 (Medium) No partition sizes in repo**: no `BOARD_*IMAGE_PARTITION_SIZE` anywhere
  (proprietary `BoardConfigVendor.mk` supplies them) — an oversized `system.img` for the
  2.4 GB SYSTEM partition is caught by nothing here. Vendor the sizes in.
- **D7 (Low) fstab drift**: `/system` has no verity (consistent with no dm-verity on 3.4 —
  i.e. no verified boot at all; state it plainly), no `/metadata` entry despite the root
  folder, legacy `voldmanaged=` lines likely ignored on A17; Android-5.1.1 stock fingerprint
  shipped on Android 17 (`lineage_n1awifi.mk:37`); HANDOFF §4's claim that `PRODUCT_NAME`
  was removed is stale (still at `:29`). No duplicate keys *within* either
  `system_prop.mk` (checked) — conflicts are only across trees.
- **D8 (Medium) Secure decoder advertised without Widevine** (`media_codecs.xml:150-163`):
  `OMX.Exynos.avc.dec.secure` (secure-playback required) remains while Widevine is disabled
  and secure-codec support flags are `false` — DRM AVC routes to a codec that cannot
  allocate secure buffers. Delete the `.secure` entry. Low: board codec flags claim
  HEVC/VP9 OMX with no XML entries; `concurrent-instances max=16` on a single MFC.

### Scripts (all `set -euo pipefail`, host vars quoted, partition numbers match DEV_NOTES)

- **S1 (High) `flash-beta2.sh` has no device-identity check and no boot.img**: it
  SHA-verifies the image, then flashes to whatever `adb wait-for-recovery` finds and zeroes
  `mmcblk0p11` — any non-P600 in recovery gets a raw Samsung image; a stale boot partition
  paired with the new system fails silently. Reuse install-wizard's device check.
- **S2 (Medium) Raw `mmcblk0pN` everywhere, never by-name**: correct for P600 today, one
  wrong attached device away from overwriting the wrong partition. Resolve
  `/dev/block/platform/dw_mmc.0/by-name/…` on-device and abort on mismatch; no script
  passes `adb -s <serial>` either.
- **S3 (Medium) Verify-then-mutate + abort-before-BCB-clear** (`install-wizard.sh:118-120`,
  `flash-beta2.sh:27-31`): `e2fsck` runs *before* the R/W mutations (`chmod metadata`,
  deleting the cas rc), so what's verified isn't what boots; and with `set -e`, a failing
  `e2fsck`/chmod aborts before the BCB clear → tablet loops into TWRP. Bake mutations into
  the image; trap/move the BCB clear.
- **S4 (Medium) `restore-a13.sh` no longer restores Android 13**: flashes only
  BOOT+RECOVERY+BCB — correct when SYSTEM still held A13 (boot-swap experiments), but after
  a Beta 2 system flash it leaves an A13 boot over an A17 system. Remote block also lacks
  `set -e`/image checks (failed `heimdall detect` doesn't stop the flash). Rename or flash
  the A13 system too, and checksum the inputs.
- **S-Low:** install-wizard proceeds on *empty* `ro.product.device`, never checks `/data`
  free space before a 1.7 GB push, lets Enter skip a failed wipe (the poisoned-`/data`
  state AGENTS rule 8 warns about); `build-images.sh` uses `StrictHostKeyChecking=no` and
  its remote block lacks `set -e`. `read-breadcrumbs.sh` is read-only and fine.

---

## Appendix — Verification status (second pass, 2026-12-03)

Top findings re-read at the cited lines; quote-level evidence was reproduced for:
init breadcrumbs (21 refs), `RebootSystem` dead code (`reboot_utils.cpp:150`),
`wait_for_prop` + `/system/bin/false` (`netbpfload.rc`), forced-permissive early return
(`selinux.cpp:115`), missing InputFlinger files (find = 0), per-event property read
(`UnwantedInteractionBlocker.cpp:358`), unlatched `mAbsMtPalm = (value != 0)`,
Codec2 heap copy + silent fallback (`CCodecBuffers.cpp:1612-1623`), BPF fail-open returns
(`BpfNetMapsUtils:217,244`), IpClient silent `nlOk || setIPv4Address` (`:3972`),
HANDOFF §4's “copying the files in `device-tree/`” (`HANDOFF.md:124`), the spaced prop
(both `system_prop.mk:66`), double matrix assignment (`BoardConfigCommon.mk:53,92`), and
both flash scripts in full. **Nothing was refuted.** Nuances recorded: N3's hang is masked
on Beta 2 by the `bpf.progs_loaded=1` default prop (the snapshot alone is still broken);
S4's restore gap only bites once SYSTEM holds A17; I1's compile-failure vs silent-semantics
branch depends on whether the build tree supplies the missing files from elsewhere —
either way `patches/` alone does not reproduce the shipped binary.

**Live cross-checks (tablet, 2026-12-03):** `ro.adb.secure=0`, SELinux `Permissive`,
screen timeout 600000 ms (Never mode available but not currently selected),
`sec_e-pen`/`sec_touchscreen` input devices present with the port's IDC/keylayout files,
and `diff` of the three duplicated config files confirms M-2 divergence exactly as listed.

**For the fixing LLM:** collapse the config trees first (M-2/D1) and re-export non-stale
init snapshots (M-1) before fixing individual bugs — otherwise fixes land in a tree nobody
builds. Then: N1/N2 deletion, I1 file restoration, B1–B3 gating, S1/S2 script safety.
Re-run each finding's cited lines before patching; if the code has moved, re-derive from
the quoted snippet rather than forcing the diff.
