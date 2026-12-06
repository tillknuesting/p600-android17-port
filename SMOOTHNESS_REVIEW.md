# Smoothness Review — Samsung SM-P600 (`n1awifi`) Android 17 Port (2026-12-03)

Perceived-smoothness (frame pacing, input latency, launch/scroll responsiveness) review of
the Beta 2 build, from repo source cross-checked against live measurements on the tablet
over `adb`. **Nothing in this review was changed on device or in source.** It is written so
that another engineer/agent can independently re-verify every claim before acting on it:
each finding states the claim, the exact source location, the verbatim live evidence, the
commands to reproduce it, what output would *falsify* it, a proposed fix, and an acceptance
test.

Companion docs: [HANDOFF.md](HANDOFF.md) (state/evidence chain), [FIXES.md](FIXES.md)
(numbered fixes; perf history = #50–55, #59), [DEV_NOTES.md](DEV_NOTES.md) (iteration
playbook), [HAL_REVIEW.md](HAL_REVIEW.md) (HAL correctness review, same date).

---

## 0. Verification protocol (read first)

1. **Charge state dominates all absolute numbers.** The thermal HAL's low-voltage sag guard
   caps CPU/GPU at `SOC <= 15%` (finding F2). The baseline in §2 was taken at **11 %
   discharging**, i.e. in the capped state (`cpufreq_max_limit=1300000`, Mali 350 MHz).
   Before comparing any frame-time number, record
   `cat /sys/class/power_supply/battery/{capacity,voltage_now,status}`,
   `/sys/power/cpufreq_max_limit`, and `/sys/devices/platform/mali.0/dvfs_max_lock`.
   For charged-state numbers, charge to > 50 % (and ideally test on battery, not charger,
   to avoid the charging thermal paths) and re-run script S1.
2. **Never run `adb root`** on booted Android 17 on this device — it kills the USB gadget
   until replug/reboot (DEV_NOTES §4). Shell is already useful; some sysfs nodes under
   `/sys/devices/system/cpu/cpufreq/interactive/` return `Permission denied` to the shell
   user — read their intended values from `init.universal5420.rc` instead (script S3).
3. **Repeat benchmarks 3× and take the median.** Single `input swipe` runs on this SoC vary
   by >20 %. Discard the first run after wake (thermal-cap release lag, F2).
4. A finding is **verified** only if its "Evidence if claim is true" reproduces; if the
   "Falsified if" output appears instead, mark it falsified in §6 and do not implement its fix.
5. Record results as **hypothesis → exact change → observed evidence → conclusion**
   (AGENTS.md §6), append perf-relevant outcomes to HANDOFF/FIXES as usual.

### Scope & method

| Area | Source reviewed | Live checks |
|---|---|---|
| Power / DVFS | `patches/.../device-common.mk`, `/vendor/etc/powerhint.json` (on device), `init.universal5420.rc` (on device) | `ps`, `service list`, cpufreq/Mali sysfs, `time_in_state` |
| Thermal-as-power-manager | `patches/.../thermal/ExynosThermal.cpp` (full file) | `dumpsys thermalservice`, battery/limit sysfs |
| Display pipeline | `patches/.../system_prop.mk` (SF props) | `dumpsys SurfaceFlinger`, `dumpsys display`, gfxinfo scroll test (S1) |
| ART / dexopt | `BoardConfigCommon.mk`, `system_prop.mk` (dalvik props) | `dumpsys package dexopt`, `getprop` |
| Scheduler / cpuset | (no cpuset config in repo — stock AOSP values ship) | `/dev/cpuset/*/cpus`, `/dev/stune`, load/`dumpsys cpuinfo` |
| Memory | `system_prop.mk`, fstab ZRAM | `/proc/meminfo`, `/proc/swaps`, `dumpsys meminfo` |

Repo paths below are relative to this repo root; `patches/device/samsung/universal5420-common/`
is abbreviated `U5K/`. Line numbers are as of 2026-12-03.

---

## 1. Environment snapshot (evidence context)

Taken 2026-12-03 19:56 UTC, device uptime ~1:04, Beta 2 (`24.0-20261201-UNOFFICIAL-n1awifi`,
`CP2A.260605.016`) + Fix #73 audio hot-patch:

```
load average: 2.27, 2.31, 2.25            # at idle, screen on, nothing foreground-heavy
battery: capacity=11, voltage_now=3649000 (3649 mV), status=Discharging
/sys/power/cpufreq_max_limit = 1300000    # sag-guard Level 1 ACTIVE (see F2)
/sys/power/cpufreq_min_limit = 250000
mali.0/dvfs_max_lock         = "350 / 350"  # GPU capped at 350 of 533 MHz
thermal HAL process: root    3288 android.hardware.thermal-service.exynos5420
power HAL process:   nobody  3291 android.hardware.power-service.example   # see F1
cpu online: 0-3                            # IKS switcher presents 4 virtual CPUs
cpuset: top-app=[] foreground=[0-4,6-7] background=[1-3] system-background=[]   # see F6
dexopt totals: 88 verify, 23 speed-profile, 1 speed, 1 unknown              # see F5
ro.dalvik.vm.enable_uffd_gc = true         # see F5 (intended false on kernel 3.4)
sys.io.scheduler property = bfq  BUT  /sys/block/mmcblk0/queue/scheduler = "noop [deadline] cfq"  # see F7
```

Hardware facts that bound everything (HANDOFF §1): Exynos 5420 (4×A15 + 4×A7 behind the
bL_switcher/IKS — only one cluster of each pair runs), Mali-T628 MP6 @ ≤533 MHz (r15p0
driver, GLES 3.1, no Vulkan), 3 GB RAM (2.84 GB visible), 2560×1600 @ 60 Hz, kernel 3.4.113
(no PSI, no schedtune/uclamp, no `userfaultfd`, no cgroup v2, no sync framework in SF build).

---

## 2. Baseline measurement (script S1) — throttled state

Script S1 (run exactly like this for comparable numbers; wakes device, launches Settings,
does 5 down-swipes + 3 up-swipes, dumps frame stats and HWC layer composition):

```bash
adb shell 'input keyevent 224; sleep 1; am start -W -a android.settings.SETTINGS'
adb shell 'sleep 2; dumpsys gfxinfo com.android.settings reset >/dev/null 2>&1;
  for i in 1 2 3 4 5; do input swipe 1280 1200 1280 500 300; sleep 1; done;
  for i in 1 2 3; do input swipe 1280 500 1280 1200 300; sleep 1; done;
  dumpsys gfxinfo com.android.settings | head -n 40;
  echo ===SF-LAYERS===; dumpsys SurfaceFlinger | grep -E "composition=|HWC missed" | head'
```

Observed 2026-12-03 (11 % battery, caps above) — **verbatim key lines**:

```
TotalTime: 2214  (Settings launch; HANDOFF Run 31 reported 724–1091 ms in charged state)
Total frames rendered: 356
Janky frames: 50 (14.04%)        Janky frames (legacy): 208 (58.43%)
50th percentile: 29ms   90th: 44ms   95th: 57ms   99th: 77ms
Number High input latency: 595   Number Slow UI thread: 22
Number Slow issue draw commands: 49   Number Missed Vsync: 4
HISTOGRAM: ... 12ms=1 17ms=1 19ms=2 20ms=1 21ms=18 22ms=12 23ms=32 24ms=39
  25ms=19 26ms=12 27ms=15 28ms=15 29ms=14 30ms=21 31ms=17 32ms=40 34ms=26 ...
50th gpu percentile: 12ms   90th gpu: 21ms   99th gpu: 4950ms
GPU HISTOGRAM: ... 12ms=95 ... 25ms=2 4950ms=7
Pipeline=Skia (OpenGL)
Memory policy: Max surface area: 4096000   Max resource usage: 196.61MB (x48)
===SF-LAYERS===
HWC missed frame count: 819
hwc: layer=0x082d composition=DEVICE (2)
hwc: layer=0x082e composition=DEVICE (2)
hwc: layer=0x082c composition=CLIENT (1)
hwc: layer=0x083  composition=CLIENT (1)
hwc: layer=0x082  composition=CLIENT (1)
```

How to read this (used by F3/F4):

- **Frame-time floor ≈ 21 ms.** Of 356 frames only 5 completed in < 20 ms, none < 12 ms,
  although median GPU work is 12 ms and vsync period is 16.67 ms. Cadence quantizes to
  ~2 vsync periods (≈30 Hz effective) even when the work fits in one.
- **Jank is draw/GPU-bound, not UI-thread-bound:** slow-issue-draw (49) ≈ janky (50);
  slow UI thread is 22.
- **7 GPU fences in the 4950 ms bucket** = fence-wait timeouts/abandoned frames, consistent
  with `latch_unsignaled` + no sync framework (F3) or Mali stalls; needs perfetto to split.
- **595 high-input-latency events > 356 frames** — input frequently arrives late relative
  to frame start (F3/F7).
- **3 of 5 layers still GPU-composited (`CLIENT`)** at 2560×1600 (F4).

### Helper: script S2 — one-shot state snapshot

Run before/after every experiment; paste output into your notes verbatim:

```bash
adb shell 'date; uptime;
  cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/voltage_now /sys/class/power_supply/battery/status;
  cat /sys/power/cpufreq_max_limit /sys/power/cpufreq_min_limit /sys/devices/platform/mali.0/dvfs_max_lock;
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq /sys/devices/platform/mali.0/clock;
  dumpsys thermalservice | grep -A5 "Current temperatures from HAL"'
```

### Helper: script S3 — pull on-device-only config

`init.universal5420.rc` (governor/IO/VM tuning, section `# P600_A17_OPT`) and
`powerhint.json` are **not in this repo**; their sources live only in the build-VM tree
(`device/samsung/universal5420-common/` ramdisk/configs). Pull the shipped copies:

```bash
adb pull /vendor/etc/init/hw/init.universal5420.rc .
adb pull /vendor/etc/powerhint.json .
grep -A40 "P600_A17_OPT" init.universal5420.rc
```

---

## 3. Findings

### F1 — No working PowerHAL: touch/launch boost path is a stub (highest value)

**Claim.** No component raises CPU/GPU/bus floors on interaction or app launch. The AIDL
`IPower/default` service is AOSP's do-nothing example HAL; `powerhint.json` is dead; the
device relies solely on the `interactive` cpufreq governor, whose shipped tuning takes
up to ~100 ms to reach the A15 cluster and never floors the GPU or memory bus.

**Source evidence.**

- `U5K/device-common.mk:298` — `android.hardware.power-service.example` in `PRODUCT_PACKAGES`.
- `U5K/device-common.mk:159` — `android.hardware.power-service.samsung-libperfmgr`
  commented out (namespace still declared at line 242: `hardware/samsung/aidl/power-libperfmgr`).
- `U5K/device-common.mk` also copies `configs/power/powerhint.json` to
  `/vendor/etc/powerhint.json` — consumed only by libperfmgr, which is not installed.
- Fix #44 (FIXES.md) records the example HAL was installed to stop a `HintManagerService`
  NPE, i.e. as a placeholder.
- Governor tuning (`init.universal5420.rc`, `on property:sys.boot_completed=1`, via S3):
  `timer_rate=20000`, `timer_slack=80000`, `min_sample_time=40000`, `hispeed_freq=650000`,
  `go_hispeed_load=75`, `above_hispeed_delay="20000 650000:40000 1200000:40000 1600000:60000"`,
  `target_loads="75 500000:80 650000:85 800000:82 1200000:88 1500000:93 1700000:97"`,
  `io_is_busy=1`, `boostpulse_duration=80000` — boostpulse is configured but nothing writes it.

**Live evidence (2026-12-03).**

```
nobody  3291  android.hardware.power-service.example        (ps -A)
service list: 25  android.hardware.power.IPower/default
powerhint.json Nodes: CPUMaxFreq [9999999,1400000,1300000,600000], CPUMinFreq [600000,0];
  Actions: INTERACTION->CPUMaxFreq=1400000 (Duration 0), INTERACTION->CPUMinFreq=600000 (Duration 0),
  LAUNCH->CPUMaxFreq=1300000 (5000 ms)   # none of this executes without libperfmgr
cpu time_in_state (58 min mixed use): 250MHz=305597, 650MHz=34766, 1300MHz=6992,
  1500MHz=384, 1600/1700/1800/1900MHz=0        # A15 top end essentially never reached
mali time_in_state: 177=17418, 266=5306, 350=50, 420=50, 480=50, 533=0
```

**Verify.**

```bash
adb shell 'ps -A | grep -i power; service list | grep -i power'
adb shell 'cat /sys/devices/system/cpu/cpu0/cpufreq/stats/time_in_state;
           cat /sys/devices/platform/mali.0/time_in_state'
adb shell 'dumpsys power | grep -iE "hint|boost" | head'   # expect no active hint sessions doing work
```

- *True if:* power process is `*.power-service.example` and top CPU/GPU frequencies stay
  near-zero in `time_in_state` after interactive use.
- *Falsified if:* a libperfmgr (or other real) power service runs, or frequencies regularly
  reach 1700–1900 MHz / 480–533 MHz during scroll/launch (watch
  `scaling_cur_freq` + `mali.0/clock` sampled during S1).

**Proposed fix.** Install a real AIDL Power HAL. Cheapest: re-enable
`android.hardware.power-service.samsung-libperfmgr` (uncomment `device-common.mk:159`,
keep the example out) and author a correct `powerhint.json` for this SoC — the shipped one
looks like an unmodified other-device sample (e.g. `LAUNCH` *lowers* CPUMaxFreq to 1300000).
Alternative: a small custom HAL in the style of `thermal/`/`ir/` implementing `setMode`,
`setBoost`, and ADPF `createHintSession`, writing: `interactive/boostpulse`,
`/sys/power/cpufreq_min_limit` (floor ~800000 during interaction),
`mali.0/dvfs_min_lock` (~350–420), `exynos5-busfreq-mif/min_freq` (800 MHz burst floor).
Must coordinate with F2: thermal caps (`cpufreq_max_limit`, `dvfs_max_lock`) remain ceilings;
boosts only raise floors beneath them.

**Risks.** Battery/heat (28 nm A15); keep boosts ≤ ~1–2 s and under thermal ceilings.
libperfmgr may need sepolicy/sysfs permission work; the example runs as `nobody`, a real
one needs a proper user + write access to the nodes above.

**Acceptance test.** Charged > 50 %: during S1, sampled `scaling_cur_freq` reaches
≥ 1500000 within ~100 ms of first swipe; cold Settings launch (`am start -W`, after
`am force-stop com.android.settings`) improves ≥ 25 % vs same-SOC baseline over 3 runs;
no new thermal severity ≥ MODERATE from boost alone in `dumpsys thermalservice`.

### F2 — Thermal HAL is a second power manager: 2 s wake lag, coupled caps, SOC-only sag cap

**Claim.** `ExynosThermal.cpp` doesn't just report temperatures — it owns CPU/GPU/charger
ceilings, polls every 2 s, and applies (a) a screen-off cap that persists for up to 2 s
after wake, (b) a single max-severity cap coupling CPU+GPU+charger to whichever sensor is
hottest (including battery), (c) no burst tolerance for SKIN/BATTERY, and (d) a low-battery
cap that triggers on state-of-charge alone even at healthy voltage. Each is a direct,
recurring smoothness tax.

**Source evidence** (`U5K/thermal/ExynosThermal.cpp`).

- Actuators/profiles: lines 87–104 (`kMitigation`: NONE 1900 MHz/unlocked GPU … SHUTDOWN
  250 MHz/177 MHz); sensors/thresholds lines 80–85 (SKIN LIGHT at 40 °C, BATTERY LIGHT 38 °C).
- Poll loop: `monitorLoop()` lines 632–674; `monotonicSleepMs(2000)` line 672.
- Burst tolerance only for CPU/GPU silicon, only ≤ MODERATE: lines 499–517.
- Sag guard: lines 538–576 — Level 1 if `SOC<=15 || V<3550 mV` → 1300 MHz/350 MHz;
  Level 2 if `SOC<=8 || V<3450 mV` → 650 MHz/266 MHz (discharging branch lines 544–557).
- Screen-off cap: lines 578–590 — screen off + charging → 650 MHz; screen off on battery →
  1000 MHz; GPU ≤ 266 MHz either way; released only on a later poll where `isScreenOff()`
  (backlight sysfs, lines 183–187) reads non-zero.
- Single max severity drives all actuators: `maxSevIdx` lines 493–536; also
  `getTemperatures()` re-polls 7+ sysfs files synchronously on the binder thread
  (lines 299–315 via `pollOnceLocked(false)`) — minor, but note for latency-sensitive callers.

**Live evidence.**

```
# 2026-12-03: SOC=11, V=3649–3676 mV (healthy), Discharging, temps CPU 29–41°C, skin 22–28°C
# -> thermal status 0 everywhere (dumpsys thermalservice), yet:
cpufreq_max_limit=1300000, mali dvfs_max_lock=350   # sag Level 1 by SOC alone
# Historical (HANDOFF §: Run 39): guard caught 3536 mV boot dip, released at 3665 mV — voltage
# path works; the SOC-only path is the over-broad part.
```

**Verify.**

```bash
# (a) SOC-only cap: at SOC<=15 discharging with V>=3600 mV and cool temps:
adb shell 'cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/voltage_now;
  cat /sys/power/cpufreq_max_limit /sys/devices/platform/mali.0/dvfs_max_lock;
  dumpsys thermalservice | grep -E "Thermal Status|mValue"'
# (b) Wake-lag: screen off 30 s (charging), then wake and sample limits every 200 ms:
adb shell 'input keyevent 26; sleep 30; input keyevent 224;
  for i in $(seq 1 15); do cat /sys/power/cpufreq_max_limit; sleep 0.2; done'
adb logcat -d -s ExynosThermalHAL | grep -E "SIOP|guard"   # timestamps of cap changes
```

- *True if:* (a) limits show 1300000/350 while temps are cool and V ≥ 3600 mV; (b) the cap
  releases 0–2 s *after* the screen is already on (logcat `SIOP CPU max ->` timestamp vs wake).
- *Falsified if:* caps track temperature/voltage only, and release within ~200 ms of wake.

**Proposed fix.** (1) Split polling: keep 2 s thermal period but check backlight (and apply/
release screen-off caps) on a ~200 ms lightweight path, or drop the main period to 500 ms
whenever the screen is on. (2) Decouple actuators: CPU cap from CPU/skin, GPU cap from
GPU/skin, charger SIOP from battery — not one `maxSevIdx`. (3) Give SKIN a short burst
allowance (e.g. 2 samples) and consider SKIN LIGHT 42 °C. (4) Make the sag guard
voltage-led: enter Level 1 on `V<3550 mV` (keep hysteresis), use SOC only to *tighten*
(e.g. SOC≤8 *and* V<3600), so a cool 11 % / 3.68 V device runs uncapped.

**Risks.** The screen-off/charging caps exist because unattended charging previously caused
thermal resets (Fix #59) — do not weaken the screen-off caps themselves, only their release
latency. Sag guard exists to prevent eDP brownout flashes on aged cells (Fix #70) — keep the
voltage thresholds; validate any change by app-switching at ~10 % SOC watching for flashes.

**Acceptance test.** Wake-from-charging: `cpufreq_max_limit` back to temperature-appropriate
value ≤ 300 ms after display on (sampled as in (b)); overnight screen-off charging still caps
at 650 MHz; at 10–15 % SOC with V ≥ 3650 mV no cap applies; induced load at V < 3550 mV still
caps within one poll.

### F3 — Frame pacing: synthetic vsync, unsignaled latching, no backpressure → 2-vsync quantization

**Claim.** SurfaceFlinger runs without hardware vsync or the sync framework, latches buffers
without waiting for release fences, and applies no backpressure. Combined with untuned
vsync offsets this produces the observed ~21 ms frame-time floor (nothing lands in a single
16.67 ms period), GPU fence timeouts, and input that frequently misses its frame — the
"everything is ~30 Hz" feel even when render work fits in one period.

**Source evidence** (`U5K/system_prop.mk`).

- Line 66: `ro.surface_flinger.running_without_sync_framework = true` (note spaces around
  `=`; live value is `true`, so it parses — but clean this up when touching the area).
- Line 67: `ro.surface_flinger.max_frame_buffer_acquired_buffers = 3`.
- Line 68: `debug.sf.latch_unsignaled=1`.
- Line 136: `debug.sf.disable_backpressure=1`.
- Lines ~132–135: `use_content_detection_for_refresh_rate=false`,
  `enable_frame_rate_override=false`, `set_idle_timer_ms=0`, `set_touch_timer_ms=0` (60 Hz
  lock — good, see §4). No `vsync_event_phase_offset_ns`, `vsync_sf_event_phase_offset_ns`,
  or `ro.surface_flinger.set_duration_*` props anywhere in the file (grep to confirm).

**Live evidence** (§2 plus the following from `dumpsys SurfaceFlinger`, 2026-12-03).

```
Build configuration: [sf ... RUNNING_WITHOUT_SYNC_FRAMEWORK=1 NUM_FRAMEBUFFER_SURFACE_BUFFERS=3]
activeMode={... resolution=2560x1600, vsyncRate=60.00 Hz}
app: VSyncState={displayId=0, count=48133, synthetic}
hwVsyncState=Disallowed / pendingHwVsyncState=Disabled / "No Last HW vsync"
HWC missed frame count: 768 at first check -> 819 after S1
DisplayDeviceInfo: appVsyncOff 1000000 (1 ms), presDeadline 16666666
getprop | grep -iE "vsync|phase|duration|offset"   -> (no matches)
```

**Verify.**

```bash
adb shell 'dumpsys SurfaceFlinger | grep -iE "synthetic|RUNNING_WITHOUT|HW vsync|hwVsyncState|missed frame"'
adb shell 'getprop debug.sf.latch_unsignaled; getprop debug.sf.disable_backpressure;
           getprop ro.surface_flinger.running_without_sync_framework'
# then run S1 and inspect HISTOGRAM/GPU HISTOGRAM as in §2
```

- *True if:* vsync is `synthetic` with no HW vsync, both debug props are `1`, and S1 shows
  the 21 ms floor + 4950 ms GPU bucket entries in the charged state too.
- *Falsified if:* charged-state S1 shows substantial mass at 16–18 ms (floor is then a pure
  F2-throttle artifact) — in that case deprioritize this finding, keep the props as-is.

**Proposed experiments (one at a time, S2+S1 around each, charged state).**

1. `debug.sf.latch_unsignaled=0` (needs SF restart/reboot — bake via `system_prop.mk` or
   `setprop` + `stop surfaceflinger; start surfaceflinger` in TWRP-free test builds; note
   `ro.*` props need a rebuild). Watch for tearing vs fence timeouts disappearing.
2. Phase tuning: `ro.surface_flinger.vsync_event_phase_offset_ns` /
   `vsync_sf_event_phase_offset_ns` (try app offset 1000000→2000000) and scheduler
   durations if supported by this SF build (`dumpsys SurfaceFlinger | grep -i duration`).
3. Investigate real HW vsync: does `hwcomposer.exynos5.so`/`libhwc2on1adapter` deliver
   FIMD vsync events SF can enable (`hwVsyncState=Enabled`)? If the HWC1 vsync ioctl path
   works, removing `running_without_sync_framework` is the root fix; expect this to be the
   hardest item here (kernel 3.4 sync/ptimeline limits are why it was disabled — see
   HANDOFF graphics history).
4. Perfetto trace (gfx/input/sched) during S1 to attribute the 21 ms floor precisely
   (app deadline vs SF latch vs present) before changing offsets blindly.

**Risks.** Tearing, added latency from fence waits, or SF stalls if Mali/KDS fences
misbehave without unsignaled latching. Keep each experiment independently revertible.

**Acceptance test.** Charged-state S1 median-of-3: meaningful mass (≥25 % of frames) at
16–18 ms, p50 ≤ 20 ms, zero 4950 ms GPU fences, no visible tearing on a slow diagonal
swipe, HWC missed-frame delta per S1 run not worse than baseline.

### F4 — GPU-bound compositing at 2560×1600: CLIENT layers, slow Mali DVFS, oversized HWUI caches

**Claim.** Even with HWC overlays working (Fix #50), several full-screen layers composite
on the GPU every frame, the Mali DVFS ramps slowly and (per F1) has no interaction floor,
and HWUI cache sizing assumes a much larger-RAM device. The result: draw-command issue —
not app UI-thread work — is the binding constraint on scroll.

**Source/live evidence.**

- S1: `Slow issue draw commands: 49` ≈ `Janky frames: 50`; `Slow UI thread: 22`;
  GPU p50 12 ms **at the 350 MHz cap** (so ~8 ms equivalent at 533 MHz — still half the
  frame budget for Settings, a mostly-flat list).
- S1 layer list: 2× `DEVICE`, 3× `CLIENT` (status/navigation-type layers composite into
  the client target on GPU each frame at 4.1 Mpx).
- gfxinfo memory policy: `Max resource usage: 196.61MB` per GPU context; `Contexts: 2`.
  No `ro.hwui.*cache*` props in `system_prop.mk` → AOSP defaults scaled by 320 dpi density
  (`ro.sf.lcd_density=320` live).
- Mali DVFS live: `dvfs_governor=Interactive` (good, Fix #52), `highspeed_clock=480`,
  `highspeed_load=75`, `dvfs_period=100`, `time_in_state` dominated by 177 MHz, 533 MHz
  unused this boot; `dvfs_min_lock` never raised (no PowerHAL, F1).
- RenderEngine: `debug.renderengine.backend=threaded` (`system_prop.mk`), driver
  `OpenGL ES 3.1 v1.r15p0-00rel0` (2016) — threaded SkiaGL command submission on r15p0 is a
  known-weak path; no alternative backend available without driver work, so treat as context,
  not an action item.

**Verify.**

```bash
adb shell 'dumpsys SurfaceFlinger | grep "composition=" '          # during scroll (screen on)
adb shell 'cat /sys/devices/platform/mali.0/{dvfs_period,highspeed_load,highspeed_clock,clock,utilization}'
adb shell 'dumpsys gfxinfo com.android.settings | grep -A3 "Memory policy"'
adb shell 'getprop | grep -i hwui'                                  # expect no cache-size props
```

- *True if:* ≥2 `CLIENT` layers during ordinary scroll and no `ro.hwui.*cache*` props.
- *Falsified if:* all layers are `DEVICE` in normal UI (then the cost is app rendering,
  not composition — re-attribute with perfetto `gpu` track).

**Proposed fixes.**

1. Interaction GPU floor via F1 (Mali min-lock 350–420 MHz + MIF floor during touch/launch).
2. Set explicit HWUI cache budgets appropriate to 2.84 GB RAM, e.g.
   `ro.hwui.texture_cache_size`, `ro.hwui.layer_cache_size`, `ro.hwui.r_buffer_cache_size`,
   `ro.hwui.path_cache_size` (halve defaults first, then measure cache-thrash via
   `dumpsys gfxinfo` cache stats) — frees RAM for page cache/apps (see also F6).
3. Reduce CLIENT composition: identify the 3 CLIENT layers
   (`dumpsys SurfaceFlinger --list` + layer dump) and check for the usual blockers
   (rounded corners, shadows, secure/protected, color transform). Only act if a cheap
   overlay-compatible change exists; do not destabilize the HWC1 path for this.
4. Opt-in reduced render resolution ("performance mode"): `wm size 1920x1200` /
   `wm density 240` cuts pixel work ~44 % (4.10 → 2.30 Mpx). Test as a user toggle, not a
   default — S-Pen/reading use cases want native resolution.

**Risks.** Smaller caches can thrash on image-heavy apps; resolution scaling affects
density-dependent layouts and must reset cleanly (`wm size reset`, `wm density reset`).

**Acceptance test.** Charged S1: GPU p50 drops ≥ 30 % (items 1+2) with no cache-thrash
regression in a Gallery/Jelly scroll; resolution mode shows the expected ~1.5–1.8× GPU-time
improvement and restores cleanly.

### F5 — ART runs mostly `verify`: dexpreopt exists on paper, AOT doesn't land; UFFD-GC prop contradicts intent

**Claim.** Most code — including most system apps — runs from `verify`-only dex (vdex, no
compiled oat), so JIT warm-up/recompilation regularly lands on interactive paths, and
background dexopt is too throttled to ever fix it. Separately, the live
`ro.dalvik.vm.enable_uffd_gc=true` contradicts the port's intent of `false` on a kernel
without `userfaultfd`.

**Source/live evidence.**

- `U5K/BoardConfigCommon.mk:61-62`: `WITH_DEXPREOPT_BOOT_IMG_AND_SYSTEM_SERVER_ONLY ?= false`,
  `WITH_DEXPREOPT := true`. But live `pm.dexopt.*`: `first-boot=verify`, `post-boot=verify`,
  `boot-after-ota=verify`, `bg-dexopt=speed-profile`, `install=speed-profile`.
- Live totals (two independent samples, identical): `88 verify, 23 speed-profile, 1 speed,
  1 unknown` (`dumpsys package dexopt | grep -o 'status=[a-z-]*' | sort | uniq -c`).
  Spot entries show `[status=verify] [reason=vdex]` for system/APEX apps. (Fix #54 records
  a one-time manual `-m speed` compile of core UI packages during Run 31 — that state does
  not survive in the Beta 2 image; verify per-package before assuming.)
- bg-dexopt throttling stack: `dalvik.vm.background-dex2oat-threads=2`,
  `dalvik.vm.dexopt.thermal-cutoff=2` (`system_prop.mk`, Runs 31/35), plus F2 screen-off
  650 MHz cap while charging — i.e. dexopt runs slowest exactly when it is scheduled.
- Live dalvik props: `usap_pool_enabled=true` (good), `dex2oat-threads=4`,
  `heapgrowthlimit=192m`, `heapsize=512m`, `systemuicompilerfilter=speed`,
  `ro.dalvik.vm.enable_uffd_gc=true`. Kernel 3.4 has no `userfaultfd` (HANDOFF §1);
  `logcat -d | grep -i uffd` produced no lines on 2026-12-03, so harm is **unproven** —
  ART may fall back silently. Treat as a config-consistency bug to pin down, not a proven
  jank source.
- JIT is the dual-view W^X path with the ashmem fallback from Fix #41 (no `memfd_create`) —
  functional, but every profile-guided recompilation is paid in-process on A15/A7 threads.

**Verify.**

```bash
adb shell 'dumpsys package dexopt | grep -o "status=[a-z-]*" | sort | uniq -c'
adb shell 'dumpsys package dexopt | grep -A2 -E "com.android.systemui|org.lineageos.jelly|com.android.launcher3" | head -n 30'
adb shell 'getprop | grep -E "pm.dexopt|uffd|usap|dex2oat-threads|heapgrowth|heapsize"'
adb shell 'logcat -d | grep -iE "uffd|userfaultfd|Concurrent copying|Mark compact" | head'
```

- *True if:* `verify` is the overwhelming status, core UI packages included.
- *Falsified if:* SystemUI/Launcher3/Settings/Jelly show `status=speed`/`speed-profile`
  with `[reason=prebuilt]`/`bg-dexopt` (then only the long tail is `verify` — normal).

**Proposed fix.** Ship build-time compilation for the interactive set instead of relying on
bg-dexopt: `PRODUCT_DEXPREOPT_SPEED_APPS` (or equivalent speed-profile with bundled `.prof`
baseline profiles) for SystemUI, Launcher3, Settings, LatinIME/input method, Jelly —
accepting the larger `system.img` (watch the 2.4 GB SYSTEM partition). Optionally raise
`pm.dexopt.first-boot` to `speed-profile` for system apps only if first-boot time stays
acceptable (~40–60 s today). Pin `ro.dalvik.vm.enable_uffd_gc=false` (via
`PRODUCT_ENABLE_UFFD_GC := false` actually reaching the build — find why the E2-era setting
didn't stick) or document with log evidence which GC ART selects and remove the ambiguity.

**Risks.** Larger system image / longer first boot; speed (vs speed-profile) wastes space
on rarely-run code. Re-check `e2fsck` and partition size after enabling (DEV_NOTES §1–2).

**Acceptance test.** After flash + first boot: core set shows `speed`/`speed-profile`;
cold Settings launch improves vs same-SOC baseline; `dumpsys gfxinfo` slow-UI-thread count
in S1 does not regress; no bg-dexopt storms (`top` during idle charging).

### F6 — Scheduler topology for a different SoC: broken cpusets, no background deprioritization, generic native code

**Claim.** Task placement assumes 8 online CPUs; under the IKS switcher only 0–3 exist, two
key cpusets are empty, the foreground set names nonexistent CPUs, and (no schedtune/uclamp
on 3.4) nothing gives foreground/render threads priority over background work. Idle load and
hotplug churn follow. Native libraries are additionally built for generic ARMv7.

**Live evidence (2026-12-03, reproduced twice).**

```
top-app=[]  foreground=[0-4,6-7]  background=[1-3]  system-background=[]   (/dev/cpuset/*/cpus)
/sys/devices/system/cpu/online = 0-3
ls /dev/stune  -> (absent);  getprop | grep -iE "sched|cpuset|stune|uclamp" -> only sys.io.scheduler
load average ~2.2 at idle; dumpsys cpuinfo shows recurring thread_hotplug_ (~1.1%) and ueventd (~1.3%)
Mem: MemTotal 2840064 kB, MemAvailable 1687596 kB at idle; SwapTotal(zram) 1419860 kB, 0 used;
  system_server RSS ~415 MB (top RES), 313 processes total, 3x usap32 (~41 MB RSS each, largely shared),
  webview_zygote ~50 MB resident
sys.lmk.minfree_levels = 18432:0,23040:100,27648:200,32256:250,36864:900,46080:950  (old minfree LMK; no PSI on 3.4)
vm: swappiness=100, vfs_cache_pressure=80, dirty_ratio=15, dirty_background_ratio=5, page-cluster=0 (init rc — sensible)
```

**Source evidence.** No cpuset/`task_profiles.json` override exists in this repo (stock AOSP
ships); `U5K/BoardConfigCommon.mk:49` `TARGET_CPU_VARIANT := generic` while line ~50 sets
`TARGET_CPU_VARIANT_RUNTIME := cortex-a15` (ART only). Empty `top-app`/`system-background`
likely means "inherit parent (all CPUs)" in cgroup-v1 semantics — i.e. no separation at all —
but a verifier should confirm effective affinity of a foreground app (`taskset`/proc status)
rather than assume.

**Verify.**

```bash
adb shell 'for d in top-app foreground background system-background restricted; do echo -n "$d=["; cat /dev/cpuset/$d/cpus; echo -n "] "; done; echo; cat /sys/devices/system/cpu/online'
adb shell 'grep -E "Cpus_allowed" /proc/$(pidof com.android.systemui)/status; cat /dev/cpuset/top-app/tasks 2>/dev/null | head'
adb shell 'uptime; dumpsys cpuinfo | head -n 25'
adb shell 'cat /proc/meminfo | head -n 22; cat /proc/swaps; cat /sys/block/zram0/comp_algorithm'
```

- *True if:* cpuset values reproduce as above **and** foreground tasks show all-CPU affinity
  indistinguishable from background tasks.
- *Falsified if:* `Cpus_allowed_list` shows meaningful foreground/background separation
  despite the empty sets (then this reduces to cosmetics + the generic-variant item).

**Proposed fix.** Ship a device `task_profiles.json`/cpuset init for the 0–3 reality:
`top-app=0-3`, `foreground=0-3`, `background=0-3` but with cgroup-v1 `cpu` controller shares
(foreground/top-app ≫ background) since CPU *partitioning* makes little sense on a single
IKS virtual cluster — shares are the lever that exists on 3.4. Investigate the idle
`thread_hotplug`/`ueventd` churn (perfetto sched track; suspect switcher/hotplug policy or
a chatty driver uevent). Rebuild with `TARGET_CPU_VARIANT := cortex-a15` (keep runtime
variant) for native-code scheduling/NEON tuning in Skia/SQLite/etc. Consider enabling the
cached-app freezer (freezer cgroup exists on 3.4) if A17's implementation doesn't require
cgroup v2 on this build — verify in source first.

**Risks.** Wrong shares can starve audio/camera threads (they run at raised priority
already); CPU-variant change is a full rebuild and must re-pass the whole smoke suite.

**Acceptance test.** Foreground scroll during a background load (e.g. `cmd package compile -a`
or a large download) degrades S1 p90 by <25 % (vs unloaded), idle 1-min load average < 1.0,
no audio underruns (`dumpsys media.audio_flinger`) during the loaded scroll.

### F7 — Small items: animation scale, input prediction mismatch, resident bloat, stale props

Individually minor, listed for completeness. Verify each before acting.

1. **Animation scales 1.0× at 4.1 Mpx.** Live: `window_animation_scale=1.0`,
   `transition_animation_scale=1.0`, `animator_duration_scale=null` (default 1.0). At ~30 Hz
   effective cadence (F3), full-length animations sample coarsely and feel sluggish.
   *Experiment (runtime, reversible):*
   `adb shell 'settings put global window_animation_scale 0.5; settings put global transition_animation_scale 0.5; settings put global animator_duration_scale 0.5'`
   — assess subjectively + S1; consider shipping 0.5 as the device default via overlay.
2. **Motion prediction horizon vs 30 ms frames.** `persist.input.enable_motion_prediction=true`
   (Fix #61, for S-Pen ink). Prediction tuned assuming ~16 ms frames can overshoot/rubber-band
   for finger scroll while F3 stands. *Experiment:* A/B `setprop persist.input.enable_motion_prediction false`
   (needs InputFlinger restart/reboot to take effect — verify) for touch scroll feel; keep
   S-Pen latency checked separately — do not regress pen ink to fix finger scroll.
   Related: 595 high-input-latency events in S1 — attribute via perfetto `input` track
   before changing resampling settings.
3. **Persistent AudioFX.** `org.lineageos.audiofx` (uid u0_a106) resident ~118 MB RES with
   ~1:44 CPU over 58 min uptime, although HANDOFF §13 shows the bundled player never opens
   an effects session with it. *Fix candidates:* drop `persistent` from its manifest overlay
   or leave process management to LMK; verify EQ still attaches after the change using the
   §13 broadcast test.
4. **Sensors HAL idle CPU.** `android.hardware.sensors@1.0-service.exynos5420` ~20 s CPU /
   58 min at idle (`top` TIME+). Check poll rates/fifo batching in the 1.0 HAL
   (`dumpsys sensorservice | grep -iE "active|rate"`); may be the light sensor driving
   auto-brightness — confirm before touching.
5. **Stale/misleading props.** `sys.io.scheduler=[bfq]` while kernel runs `deadline`
   (set by init rc — the prop is never updated); `system_prop.mk:66-67` spaces around `=`.
   Remove/fix so future debugging doesn't chase ghosts. Also `ro.build.fingerprint` still
   reports the 5.1.1 stock fingerprint (intentional for some checks; noted, not perf).
6. **USAP pool sizing.** `usap_pool_size_min=1/max=3` + webview_zygote are launch-friendly;
   on 2.84 GB keep an eye on LMK kills (`dumpsys activity lru`, `logcat | grep -i lowmemory`)
   before considering a larger pool after F5 lands.

---

## 4. Already good — do not regress

Verified live 2026-12-03; keep these through any rework:

- **Real 60.00 Hz panel + HWC overlays** (Fixes #50/#51): single 2560×1600 @ 60.000004 Hz
  mode, `DEVICE` composition for app layers, content-detection/frame-rate-override off.
- **Blur fully disabled:** `ro.surface_flinger.supports_background_blur=0`,
  `ro.launcher.blur.appLaunch=0`, `ro.sf.blurs_are_expensive=1`, `persist.sys.sf.disable_blurs=1`.
- **Storage/VM basics:** kernel scheduler actually `[deadline]`, `read_ahead_kb=256`,
  `page-cluster=0`, `noatime` on `/data`+`/cache`, LZ4 ZRAM 1.39 GB allocated (0 used at idle),
  `persist.sys.binary_xml=true`, `TARGET_BOOTANIMATION_HALF_RES := true`.
- **Thermal safety shape** (Fix #59): burst-tolerant silicon thresholds, kernel TMU failsafe
  `1400 1000 650 650`, screen-off charging cap preventing unattended resets — F2 changes
  only latency/coupling/trigger choice, not these ceilings.
- **USAP + `systemuicompilerfilter=speed`**, S-Pen DIRECT mode with palm rejection (Fix #61)
  — input work in F7 must not regress pen latency.

Historical context (HANDOFF Run 31): Settings scroll jank 85.37 % → 18.33 % and p50
101 ms → 24 ms were achieved by Fixes #50–55 in the charged, uncapped state. This review's
remaining items are about latency/pacing and the throttled/low-battery states, not about
re-litigating those throughput wins.

---

## 5. Suggested implementation order

1. **Charge > 50 %, re-baseline with S1×3, fill §6 (charged row).** No fix work before this.
2. **F1 real PowerHAL** (unblocks F4-item-1 and gives F2 a floors-vs-ceilings split).
3. **F2 thermal latency/decoupling** (small, self-contained C++ change + hot-pushable .so/binary
   per DEV_NOTES §3 fast path).
4. **F3 pacing experiments** (perfetto first; one prop at a time).
5. **F5 dexpreopt** (next full `systemimage`; combine with F7-item-5 prop cleanups).
6. **F6 cpuset/shares + idle-churn hunt; `TARGET_CPU_VARIANT` with the next full rebuild.**
7. F4 cache budgets / resolution toggle and F7 items opportunistically.

---

## 6. Verifier checklist (fill in, do not delete rows)

Copy this table into your session notes/HANDOFF entry with outcomes. `Evidence` = paste the
decisive command output (or its S2 snapshot id), not a paraphrase.

| # | Claim (short) | Verify commands | Expected if true | Outcome (verifier/date) | Evidence |
|---|---|---|---|---|---|
| F1 | PowerHAL is example stub; top freqs unused | §F1 `ps`/`service list`; `time_in_state` (CPU+Mali) | `power-service.example`; 1.6–1.9 GHz & 533 MHz ≈ 0 | | |
| F2a | Sag cap by SOC alone at healthy V | §F2 (a) | 1300000/350 at V≥3600 mV, cool temps, SOC≤15 | | |
| F2b | Screen-off cap releases late after wake | §F2 (b) sampling | release >300 ms (up to ~2 s) after display on | | |
| F2c | One severity caps CPU+GPU+charger (source) | read `ExynosThermal.cpp:493-536` | single `maxSevIdx` → `kMitigation[]` | | |
| F3 | Synthetic vsync; latch/backpressure; 21 ms floor | §F3 dumpsys/getprop; S1 charged | `synthetic`, props=1, S1 floor ~21 ms + 4950 bucket | | |
| F4 | CLIENT layers + no HWUI cache props | §F4 commands | ≥2 CLIENT in scroll; `getprop \| grep hwui` empty of caches | | |
| F5 | dexopt mostly `verify`; uffd prop=true | §F5 commands | verify ≫ speed-profile; uffd=true on 3.4 | | |
| F6 | Cpusets empty/wrong; no fg/bg separation | §F6 commands incl. `Cpus_allowed` | values as §1; fg≈bg affinity | | |
| F7.1 | Animator scales 1.0 | `settings get global *_animation_scale` | 1.0/1.0/null | | |
| F7.3 | AudioFX persistent ~118 MB | `top -b -n 1 \| grep audiofx`; `dumpsys meminfo org.lineageos.audiofx` | resident at idle, no sessions | | |
| Base-C | Charged baseline (needed for F1/F3/F4 tests) | S2 + S1 ×3 at SOC>50 %, caps=1900000/unlocked | record medians: p50/p90/GPU p50/launch ms | | |

---

## 7. Open questions / not assessed (need traces, not opinions)

- Exact attribution of the 21 ms floor (app deadline vs SF latch vs HWC present) — needs a
  perfetto `gfx`+`sched`+`input` trace during charged-state S1. Do not tune phase offsets
  before this exists.
- Cause of the 4950 ms GPU fences (Mali r15p0 job timeouts vs SF latch behavior) — same trace.
- Whether HWC1→HWC2 adapter can expose usable HW vsync on FIMD with kernel 3.4 sync —
  investigate in `hwcomposer.exynos5.so` source on the VM before promising F3-item-3.
- Which GC ART actually selects given `uffd_gc=true` without `userfaultfd` — needs ART
  verbose GC logging (`-verbose:gc` via `dalvik.vm.extra-opts` on a test build) or runtime
  source read; no log evidence either way today.
- Identity of the 3 CLIENT layers and whether any can cheaply move to `DEVICE`.
- Source of idle `thread_hotplug`/`ueventd` activity (load ~2.2) — perfetto sched track.

---

## 8. Provenance

- Review date / device state: 2026-12-03 ~19:47–19:56 UTC, Beta 2 + Fix #73, uptime
  58–64 min, battery 11 % discharging (3.65–3.68 V), thermal status 0, 0 crashes observed
  during the review; no settings, props, files, or partitions were modified (read-only
  `adb shell` queries + the S1 swipe test + one `adb pull` of the init rc to the host).
- Every live value above was observed at least twice (two independent snapshots ~9 min
  apart agreed on: caps, cpusets, dexopt counts, processes) except the S1 scroll run,
  which was executed once in the throttled state — treat its absolute percentiles as
  single-sample and re-run per §0 rule 3.
- Historical/uncapped comparison numbers are quoted from HANDOFF (Runs 31/35/38–40) and
  FIXES (#50–55, #59, #61, #70), not re-measured in this review.




