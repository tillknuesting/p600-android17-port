# TASKS.md — Implementation backlog for Neon (from Muse reviews, 2026-12-03)

This is the single hand-off list for implementing everything the recent Muse reviews
found. Each task points to the review section that contains the evidence, exact commands,
and acceptance tests — **read that section before starting the task**; this file only
sequences and summarizes.

| Review doc | What it covers |
|---|---|
| [SMOOTHNESS_REVIEW.md](SMOOTHNESS_REVIEW.md) | Perceived smoothness: F1 PowerHAL stub, F2 thermal HAL policy/latency, F3 frame pacing, F4 GPU/composition, F5 ART dexopt, F6 scheduling/cpusets, F7 small items |
| [CAMERA_SETTINGS.md](CAMERA_SETTINGS.md) | Camera exposure & settings fix — **code already implemented in repo, not built/flashed/verified** |
| [HAL_REVIEW.md](HAL_REVIEW.md) | HAL correctness bugs (same-date review). Included as T9 because its camera/thermal items touch the same files as T1/T2 |

## Instructions for the implementer (all tasks)

1. **Verify the claim first.** Every finding has "Verify / true if / falsified if"
   commands. If it falsifies, mark the task `FALSIFIED` here with the evidence and skip
   the fix — do not implement on faith.
2. **Ground rules** (AGENTS.md, DEV_NOTES.md): never `adb root` on booted A17; TWRP stays
   in RECOVERY; clear BCB (`mmcblk0p11`) after every TWRP flash; keep a rollback binary
   for anything you hot-push; plug the tablet in (charge state changes perf caps and
   therefore invalidates comparisons — record S2 snapshot with every measurement).
3. **Build discipline:** start the GCP VM only to build, stop it immediately after pulling
   artifacts (DEV_NOTES §7). Single-module builds + TWRP hot-push wherever the task says
   "module"; full `systemimage` only where stated. Bake every verified change into BOTH
   the VM tree and this repo's `patches/` copy (diff both ways before stopping the VM).
4. **One variable at a time.** Especially T5 (pacing props) and anything thermal.
5. **Record results** as hypothesis → exact change → observed evidence → conclusion, in
   FIXES.md (next free number; camera = #74) and a HANDOFF.md run entry. Update the task
   status table below and the source doc's status/checklist (§6 of SMOOTHNESS_REVIEW,
   §8 of CAMERA_SETTINGS) as you complete each item.
6. **File conflicts:** T1 and T9-camera edit the same provider file; T2 and T9-thermal
   edit `ExynosThermal.cpp`. Do the earlier task first and rebase the later one onto it —
   never parallel-edit those files.

## Status board (update as you go: TODO / IN PROGRESS / DONE / FALSIFIED / BLOCKED)

| # | Task | Status | Depends on | Build type |
|---|---|---|---|---|
| T0 | Charged-state smoothness baseline | TODO | — | none (adb only) |
| T1 | Camera settings: build, flash, verify (code ready) | TODO — code in repo | — | module hot-push |
| T1b | Camera statics correction from probe log | TODO | T1 | module hot-push |
| T2 | F2 Thermal HAL: wake latency, decoupled caps, voltage-led sag guard | TODO | T0 for numbers | module hot-push |
| T3 | F1 Real PowerHAL (touch/launch/ADPF boosts) | TODO | T0 | module(s) hot-push, may grow |
| T3b | Boot-time reduction (early floors/tuning, APEX, boot work trim) | TODO | T0 (+T3 for BOOT boost; T5 is item 2) | init rc / props; flattened APEX = full systemimage |
| T4 | F3 Frame pacing: perfetto attribution, then prop experiments | TODO | T0, T2/T3 preferred first | props/rebuild per experiment |
| T5 | F5 Build-time dexpreopt for core apps + UFFD-GC prop fix | TODO | — | full systemimage |
| T6 | F6 Cpuset/shares for IKS topology + idle churn + CPU variant | TODO | CPU variant rides T5 rebuild | ramdisk/task_profiles; full rebuild for variant |
| T7 | F4 HWUI cache budgets, CLIENT-layer audit, resolution perf mode | TODO | T3 for GPU floor | props/module per item |
| T8 | F7 small items bundle | TODO | — | mixed, mostly runtime/props |
| T9 | HAL_REVIEW top bug fixes (camera/thermal first) | TODO | T1 (camera file), T2 (thermal file) | module hot-pushes |

Suggested order: **T0 → T1(+T1b) → T2 → T3(+T3b) → T4 → T5+T6-variant (one rebuild) → T7/T8 → T9**,
batching builds per VM session but flashing/testing one change at a time.

---

## T0 — Charged-state smoothness baseline

- **Source:** SMOOTHNESS_REVIEW §0–2, scripts S1/S2/S3.
- **Goal:** trustworthy before-numbers. All review absolutes were measured at 11 % battery
  under the sag-guard cap (1.3 GHz / 350 MHz).
- **Steps:** charge > 50 % on battery (not charger); run S2; run S1 three times, keep
  medians (p50/p90/GPU p50, janky %, Settings launch ms, HWC layer split, 4950 ms bucket
  present?); fill §6 row `Base-C`.
- **Done when:** medians recorded in SMOOTHNESS_REVIEW §6 and a HANDOFF note. If charged
  S1 already shows mass at 16–18 ms, downgrade T4 per its falsification rule.

## T1 — Camera settings: build, flash, verify (code already in repo)

- **Source:** CAMERA_SETTINGS §4–6 (exact commands there — follow them verbatim).
- **Goal:** make Aperture's exposure compensation and other settings actually reach the
  ISP: EV, WB, antibanding, AE/AWB lock, AF mode, scenes, effects, FPS range, zoom
  (crop→HAL1 zoom), AE/AF metering/focus areas, JPEG thumbnail.
- **Files:** `patches/device/samsung/universal5420-common/camera/aidl/ExynosAidlCameraProvider.cpp`
  (only file changed; copy to VM tree at `device/samsung/universal5420-common/camera/aidl/`).
- **Steps:** start VM (§4.1; gcloud absent on Pi, hostname unresolvable — get natIP) →
  scp source → `m -j24 android.hardware.camera.provider-service.exynos5420` → pull
  `/vendor/bin/hw/…` binary + sha256 → **stop VM** → TWRP: back up Beta 2 binary (73,712 B),
  hot-push to `/mnt/sys/system/vendor/bin/hw/`, `e2fsck`, clear BCB, reboot (§5) →
  capture `HAL1 caps` probe (§6.0) → run §6.1 table (EV luma test -2/0/+2 with the
  raw-screencap script) + §6.2 regression suite (photo/video/torch/switch/no crashes).
- **Done when:** EV luma strictly increases with `rc=0` apply logs; every §6.1 row marked
  pass/falsified with evidence; regression suite green; recorded as Fix #74.
- **Risks/watch:** first-build compile errors (spots listed §4.3); `set_parameters` storms
  during EV drag; `"(0,0,0,0,0)"` areas convention (`rc` on default apply decides, §9);
  rollback = re-push backed-up binary (§5).

## T1b — Camera statics correction from probe log

- **Source:** CAMERA_SETTINGS §7 table.
- **Steps:** compare T1's `HAL1 caps` lines vs `buildStaticCharacteristics()`; adjust
  lock-available flags, max zoom (= max ratio/100), WB/scene/effect lists, advertised EV
  span, `MAX_REGIONS`, per-camera front/rear splits if needed; rebuild module, re-push,
  re-run §6.1 quickly; keep repo + VM copies identical (`diff`).
- **Done when:** advertised capabilities == probed HAL1 capabilities for both cameras.

## T2 — F2 Thermal HAL: wake latency, decoupled caps, voltage-led sag guard

- **Source:** SMOOTHNESS_REVIEW §F2 (verify commands (a)/(b) first). Coupling + sag
  behavior **live-validated 2026-12-04** by the sustained-burn test in HANDOFF §14
  (skin 44 °C capped the SoC with the die at 75 °C; sag L1 fired at 3.477 V / 34 % SOC;
  sustained 1.3 GHz median was governor-chosen under a 1.9 GHz cap).
- **Files:** `patches/device/samsung/universal5420-common/thermal/ExynosThermal.cpp`.
- **Changes:** (1) release screen-off caps within ~200–300 ms of wake (split backlight
  check to a fast path or 500 ms period while screen on; keep the screen-off caps
  themselves — Fix #59); (2) decouple actuators: CPU cap ← CPU/skin, GPU cap ← GPU/skin,
  SIOP ← battery (today one `maxSevIdx` drives all); (3) burst allowance for SKIN,
  consider SKIN LIGHT 42 °C; (4) sag guard voltage-led (`V<3550 mV` enters L1; SOC only
  tightens) so 11 % @ 3.68 V runs uncapped — keep voltage thresholds/hysteresis (Fix #70).
- **Verify/accept:** §F2 acceptance: cap release ≤300 ms after display-on; overnight
  screen-off charging still 650 MHz; no cap at 10–15 % with V≥3650 mV; cap still fires
  <3550 mV; app-switch at ~10 % shows no eDP brownout flashes.
- **Order note:** land before T3 so PowerHAL floors sit under final ceilings.

## T3 — F1 Real PowerHAL (highest smoothness value)

- **Source:** SMOOTHNESS_REVIEW §F1.
- **Goal:** interaction/launch boosts that don't exist today (`power-service.example`
  stub; `powerhint.json` dead; governor-only ramp ~100 ms to A15, no GPU/bus floors).
- **Files:** `device-common.mk` (uncomment `android.hardware.power-service.samsung-libperfmgr`
  at :159, remove `.example` at :298) + author a correct `powerhint.json` — OR a small
  custom AIDL Power HAL (style of `thermal/`/`ir/`) implementing `setMode`/`setBoost`/ADPF
  `createHintSession`. Either way the hint actions write: `interactive/boostpulse`,
  `/sys/power/cpufreq_min_limit` (~800000 while interacting), Mali `dvfs_min_lock`
  (350–420), `exynos5-busfreq-mif/min_freq` (800 MHz burst floor). The shipped
  `powerhint.json` is a foreign sample (`LAUNCH` even *lowers* CPUMaxFreq) — rewrite it.
- **Constraints:** boosts ≤ ~1–2 s; thermal ceilings from T2 always win (floors only);
  service needs a real user + sysfs write permissions (example ran as `nobody`).
- **Verify/accept:** §F1: `scaling_cur_freq` ≥1500 MHz within ~100 ms of first swipe in
  S1; cold Settings launch ≥25 % faster vs T0 same-SOC median (3 runs); boosts alone
  never push thermal severity ≥ MODERATE.

## T3b — Boot-time reduction (42.8 s → target ~28–34 s kernel→screen)

- **Source:** measured 2026-12-03 on Beta 2 (this section is the evidence record; no
  separate review doc). Baseline `boot_progress` (ms from kernel start; bootloader
  excluded), single boot — re-baseline charged per Measurement protocol below:
  `start 17460, preload_start 18602, preload_end 21965, system_run 23297, pms_start
  24092, pms_system_scan_start 24707, pms_scan_end 26091, pms_ready 26772, ams_ready
  36812, enable_screen 42814`. Init milestones: `event.early-init` 8.2 s,
  `event.zygote-start` 15.0 s, apexd-bootstrap 8.27 s, apexd 13.06 s, odsign 13.96 s,
  apexd-snapshotde 14.56 s, bpfloader 14.73 s, bootanim 17.70 s (`ro.boottime.*`).
  Phase costs: kernel+init→zygote ~15 s · zygote preload 3.4 s · PMS scan 2.7 s ·
  SystemServer services 10.0 s · AMS→screen 6.0 s. 77 entries under `/apex`, 173 packages.
- **Measurement protocol (every experiment):** battery > 50 % on battery (sag guard off),
  reboot, then `adb logcat -b events -d | grep boot_progress` + S2 snapshot; 3 boots,
  compare *medians per phase*, not just total; one change at a time; note bootloader
  wall-clock separately with a stopwatch if total keypress→launcher time is quoted.
  Kernel-vs-init split (currently inseparable): `adb exec-out "dd if=/proc/last_kmsg
  bs=4096"` in TWRP after a fresh boot.
- **Items, ranked (do in order; each independently revertible):**
  1. **Fast SoC/storage during boot.** `init.universal5420.rc` (`P600_A17_OPT`, pull via
     SMOOTHNESS_REVIEW script S3): move deadline/read_ahead_kb=256/VM writes from
     `on property:sys.boot_completed=1` to `on early-init`/`on init`; add a boot floor
     from early-init (`scaling_governor performance` OR `cpufreq_min_limit 1400000` +
     Mali `dvfs_min_lock` 350–420 + MIF floor), restored to the tuned interactive profile
     at `boot_completed`. Once T3 exists, re-implement as its `BOOT` boost/mode and keep
     the rc path as fallback. Floors stay under T2 thermal ceilings; check a charging
     cold boot for thermal severity and a low-battery boot for eDP sag (Fix #70) —
     if either trips, lower the floor, don't remove the guard.
  2. **Dexpreopt** — delivered by **T5**; measure its boot delta here (preload +
     SystemServer phases) so T5's acceptance includes boot numbers.
  3. **APEX cost (~8.3→14.6 s window).** First measure precisely (apexd/odsign logcat
     timestamps); then evaluate a flattened-APEX build (kills 77 loop mounts; no APEX
     updates are ever shipped for this port) in a full systemimage; fallback: trim
     unneeded mainline modules. Watch ART bootclasspath/odsign behavior on 3.4
     (no fs-verity — check what verification odsign actually does per boot).
  4. **Remove pointless serial boot work** for kernel 3.4: `bpfloader`/`netbpfload`
     (no `__NR_bpf`), `perfetto_maybe_trace_on_boot`, `profcollect`, `mmd_setup` —
     disable one at a time, confirm Networking/thread networking and crash buffer stay
     clean. Audit `init.rc` `wait_for_prop` gates before `on boot` for anything that
     can move after `boot_completed`.
  5. **Zygote preload A/B:** `ro.zygote.disable_gl_preload=true` (skips Mali EGL/GLES
     preload inside the 3.4 s window) — keep only if preload_end improves *and* first
     GL app launch (Aperture viewfinder) doesn't visibly regress.
- **Do not chase:** PMS scan (2.7 s is healthy), fsck (0), SELinux load (0.38 s), kernel
  segment (prebuilt zImage, `lpj` preset; needs kernel rebuild — out of scope per
  FUTURE_WORK.md), bootloader dwell.
- **Done when:** median `enable_screen` ≤ ~34 s over 3 charged boots with per-phase
  deltas attributed to numbered items; no thermal/sag regressions on charging and
  low-battery boots; full smoke (Wi-Fi/BT/camera per T1 §6.2) green; recorded as its
  own FIXES entry with the before/after `boot_progress` tables.

## T4 — F3 Frame pacing (measure first, then one prop at a time)

- **Source:** SMOOTHNESS_REVIEW §F3 + §7 open questions.
- **Step 0 (mandatory):** perfetto `gfx`+`sched`+`input` trace during charged S1;
  attribute the 21 ms frame floor and the 4950 ms GPU fences (app deadline vs SF latch
  vs HWC present vs Mali). Do not tune offsets before this exists.
- **Experiments (in order, S2+S1×3 around each, independently revertible):**
  1. `debug.sf.latch_unsignaled=0` — fence timeouts vs tearing.
  2. vsync phase offsets / scheduler durations (`vsync_event_phase_offset_ns` etc.).
  3. Investigate real FIMD HW vsync through `libhwc2on1adapter` (grep VM HWC source;
     hardest item — kernel 3.4 sync limits are why `running_without_sync_framework` exists).
- **Files:** `patches/…/system_prop.mk` lines 66–68/136 (also fix the ` = ` spacing nits).
- **Accept:** ≥25 % frames at 16–18 ms, p50 ≤ 20 ms, zero 4950 ms fences, no visible
  tearing, HWC missed-frame delta not worse than T0. If T0 already shows 16–18 ms mass,
  mark FALSIFIED and close.

## T5 — F5 Build-time dexpreopt + UFFD-GC prop

- **Source:** SMOOTHNESS_REVIEW §F5. Verify counts first
  (`dumpsys package dexopt | grep -o 'status=…'`, expect ~88 verify / 23 speed-profile / 1 speed).
- **Changes:** `PRODUCT_DEXPREOPT_SPEED_APPS` (or speed-profile + bundled baseline
  profiles) for SystemUI, Launcher3, Settings, LatinIME, Jelly in the product config;
  find why `PRODUCT_ENABLE_UFFD_GC := false` never landed (live
  `ro.dalvik.vm.enable_uffd_gc=true` on a no-`userfaultfd` kernel) — pin it false or
  document with ART log evidence which GC actually runs.
- **Watch:** 2.4 GB SYSTEM partition + `e2fsck` clean; first-boot time stays ~40–60 s.
- **Accept:** core set shows `speed`/`speed-profile` after first boot; cold Settings
  launch improves vs T0; no idle bg-dexopt storms.

## T6 — F6 Scheduling for the IKS topology + native CPU variant

- **Source:** SMOOTHNESS_REVIEW §F6. Live state to fix: cpusets `top-app=[]`,
  `foreground=[0-4,6-7]`, `system-background=[]` while CPUs online = 0-3; no fg/bg
  separation; idle load ~2.2 (`thread_hotplug`/`ueventd` churn); `TARGET_CPU_VARIANT :=
  generic` (`BoardConfigCommon.mk:49`).
- **Changes:** ship device cpuset/`task_profiles.json` for 0–3 with cgroup-v1 `cpu.shares`
  (fg/top-app ≫ background — partitioning makes no sense on one virtual cluster);
  perfetto sched trace to find the idle hotplug/uevent churn; `TARGET_CPU_VARIANT :=
  cortex-a15` piggybacked on the T5 rebuild; cached-app freezer only if A17's
  implementation works on cgroup v1 (verify in source first).
- **Accept:** loaded-background scroll degrades S1 p90 < 25 %; idle 1-min load < 1.0;
  no audio underruns under load; full smoke suite after variant change.

## T7 — F4 GPU/composition costs

- **Source:** SMOOTHNESS_REVIEW §F4.
- **Items:** (a) Mali interaction floor — delivered via T3, verify here; (b) explicit
  `ro.hwui.*cache_size` props sized for 2.84 GB (start at half defaults; gfxinfo shows
  196.61 MB/context today) with cache-thrash check on Gallery/Jelly; (c) identify the
  3 `CLIENT` layers in S1 and only chase cheap overlay fixes — do not destabilize HWC1;
  (d) opt-in 1920×1200/`wm density 240` performance mode as a user toggle (~44 % fewer
  pixels; must reset cleanly), never the default (S-Pen/reading).
- **Accept:** charged S1 GPU p50 −30 % for (a)+(b) without thrash; (d) shows ~1.5–1.8×
  GPU-time gain and resets cleanly.

## T8 — F7 small items bundle

- **Source:** SMOOTHNESS_REVIEW §F7 (verify each sub-item before touching it).
  1. Animator scales 0.5 as device default (runtime A/B first:
     `settings put global window_animation_scale 0.5` etc., then overlay if liked).
  2. Motion-prediction A/B for finger scroll (`persist.input.enable_motion_prediction`)
     — must not regress S-Pen ink latency (test both).
  3. AudioFX persistent 118 MB resident (HANDOFF §13: never attaches to Twelve) —
     drop `persistent`/let LMK manage; re-verify EQ attach with the §13 broadcast test.
  4. Sensors HAL idle CPU (~20 s/58 min) — check poll/batch config; may be light sensor;
     confirm via `dumpsys sensorservice` before changing.
  5. Prop hygiene: `sys.io.scheduler=[bfq]` lies (kernel runs `deadline`); `system_prop.mk:66-67`
     ` = ` spacing. Fix with T5's rebuild.
  6. USAP pool watch (LMK kill counts) after T5 — informational only.

## T9 — HAL_REVIEW top bug fixes

- **Source:** [HAL_REVIEW.md](HAL_REVIEW.md) — work its severity summary, in its stated
  priority order: camera stream-config validation + teardown UAFs (C-H1…H8), thermal
  fail-open sensors + lost severity callbacks (T-H1/H2), gralloc integer overflow (G-H1),
  ExynosMPP ctor/dtor deadlock (M-H1/H2), vibrator dropped callbacks (V1), IR silent
  failure/truncation (I1/I2). Mediums/lows per that doc's tables.
- **Coordination:** camera items edit the same provider file as T1 — implement on top of
  T1's verified version (T1 naively trusts client stream dims too; C-H1/H2 harden exactly
  that). Thermal items rebase onto T2's `ExynosThermal.cpp`. Re-run T1 §6.2 / T2
  acceptance after each.
- **Common theme to keep fixing:** silent failure — HALs swallowing sysfs/HW errors and
  reporting success to the framework.

---

## Definition of done (whole backlog)

- Status board all DONE/FALSIFIED with evidence links; FIXES.md gained one numbered entry
  per landed task; HANDOFF.md has a dated run entry per flash session; SMOOTHNESS_REVIEW
  §6 checklist filled; CAMERA_SETTINGS status line updated.
- Repo `patches/` ≡ VM tree for every touched file (`diff` clean); VM stopped; tablet
  ends on a clean boot (`sys.boot_completed=1`, crash buffer empty) with rollback
  binaries still in `/tmp`/`/data/local/tmp` noted in the run entry.

