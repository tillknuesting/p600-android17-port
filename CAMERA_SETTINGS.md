# Camera Settings Fix (exposure & co.) — implementation + build/flash/verify guide

**Status: BUILT, FLASHED, AND LIVE-VERIFIED IN BETA 3 (2026-12-06, see FIXES #77 & HANDOFF §15).**
All five pre-build review fixes (degenerate zero-area rect rejection, `jpeg-thumbnail-size-values`
probing, `cam=0` `continuous-picture` fallback, `int64_t` crop clamping, parameter apply before
`auto_focus()`) and the §7 live-probed static characteristics updates (`MAX_REGIONS`,
`VIDEO_STABILIZATION_MODES`, `AF_MODE_MACRO`, full verified effects/scenes) have been compiled into
`android.hardware.camera.provider-service.exynos5420` (SHA-256 `e31b8608…`), hot-pushed, verified
on SM-P600 hardware, and baked into the Beta 3 `system.img`.

**Live `HAL1 caps` probe results (captured 2026-12-06):**
- `cam=0` (rear): `ev=1 range=[-4,4] step=0.50 aeLock=1 awbLock=1 zoom=1 ratios=31 focusAreas=1 meteringAreas=0 fpsRanges=2 vstab=1`; `wb=[auto,incandescent,fluorescent,daylight,cloudy-daylight]`; `focus=[auto,macro,continuous-video,continuous-picture]`; `flash=[off,auto,on,torch]`; 15 scenes, 9 effects.
- `cam=1` (front): `ev=1 range=[-4,4] step=0.50 aeLock=1 awbLock=1 zoom=1 ratios=31 focusAreas=0 meteringAreas=32 fpsRanges=2 vstab=0`; `wb=[auto,incandescent,fluorescent,daylight,cloudy-daylight]`; `focus=[infinity,fixed]`; `flash=[off]`; 15 scenes, 9 effects.
- **Verification:** EV sweep `-4..-1, 0, +1..+4` invoked `ExynosCamera::setExposureCompensation(int)` with `rc=0` on both cameras; tap-to-focus cycled `af=1 -> cancelAutoFocus -> af=4` (`rc=0`); front JPEG (`376 KB`) and rear 1080p30 4 s MP4 (`2.9 MB`) saved cleanly with `0` crashes.

---

## 1. Problem & root cause (evidence)

**Symptom:** In Aperture, the exposure-compensation adjustment (and most other camera
settings) move in the UI but have no effect on the image.

**Root cause:** The custom AIDL provider *advertises* the controls but never *applies* them.

- `buildStaticCharacteristics()` advertises e.g. `ANDROID_CONTROL_AE_COMPENSATION_RANGE
  {-4,4}` step 1/2, five AWB modes, AF modes, antibanding modes — so CameraX/Aperture
  correctly shows the controls.
- `processOneRequest()` only translated: JPEG quality, JPEG orientation, AF trigger, and
  flash mode. Everything else was ignored, and `applyHal1ParametersLocked()` only pushed
  preview/picture size, JPEG settings, a **hardcoded** `continuous-picture` focus mode
  (rear) and flash into the HAL1 `set_parameters()`.
- Result metadata echoes the request settings back, so apps believe values were applied.

**The HAL1 hardware path fully supports these controls.** Verified without building
(symbols/strings in the shipped blob — reproduce with the command below):
`ExynosCamera::setExposureCompensation(int)`, `getMin/MaxExposureCompensation`,
`getExposureCompensationStep`, `setAutoExposureLock`/`isAutoExposureLockSupported`,
`setAutoWhiteBalanceLock`, `setWhiteBalance`, `setAntibanding`, `setMeteringAreas`,
`getMaxNumFocusAreas`, `setZoom`/`getMaxZoomRatio`, `setColorEffect`, `setISO`.

```bash
adb pull /system/vendor/lib/libexynoscamera.so /tmp/
strings /tmp/libexynoscamera.so | grep -iE "ExposureCompensation|ExposureLock|WhiteBalance|MeteringAreas" | sort -u
```

**Out of scope (deliberately):** manual ISO/shutter (`MANUAL_SENSOR` — this LEGACY ISP
cannot honor it honestly; HAL1 `iso-values` exists but HAL3 must not claim it), the
hardcoded AE/AF/AWB *states* in result metadata (see [HAL_REVIEW.md](HAL_REVIEW.md) — do
not change the AF state machine in the same step as this untested settings work), and
non-centered zoom (`ANDROID_SCALER_CROPPING_TYPE_CENTER_ONLY` already declared).

---

## 2. What the patch does

One file: `device/samsung/universal5420-common/camera/aidl/ExynosAidlCameraProvider.cpp`
(repo copy under `patches/…`). Locate pieces with `grep -n "probeHal1CapsLocked\|Hal3Settings\|applyHal1ParametersLocked" <file>`.

### 2.1 Runtime HAL1 capability probe (`probeHal1CapsLocked`, called once per session)

Reads `get_parameters()` once after open and parses: EV min/max/step, `whitebalance-values`,
`antibanding-values`, `scene-mode-values`, `effect-values`, `focus-mode-values`,
`flash-mode-values`, `auto-exposure-lock-supported`, `auto-whitebalance-lock-supported`,
`zoom-supported` + `zoom-ratios`, `max-num-focus-areas`, `max-num-metering-areas`,
`preview-fps-range-values`, `video-stabilization-supported`. Logs three `HAL1 caps(cam=N):`
lines (logcat tag `ExynosAidlCameraProvider`). **Every value sent to the HAL is intersected
with these lists**, so unsupported values can never reach `set_parameters()`.

### 2.2 Per-request translation (`processOneRequest` → `applyHal1ParametersLocked`)

Request keys are parsed into a `Hal3Settings` state (starting from current state, so
partial requests keep previous values). On any change, exactly one `set_parameters()`
carries the complete mapped set. Mapping:

| HAL3 request key | HAL1 key | Conversion / fallback |
|---|---|---|
| `CONTROL_AE_EXPOSURE_COMPENSATION` | `exposure-compensation` | steps × 0.5 EV → ÷ probed HAL1 step, round, clamp to probed [min,max]; request clamped to advertised −4…+4 |
| `CONTROL_AE_LOCK` (+ `AE_MODE_OFF`) | `auto-exposure-lock` | `true/false`; only if `…-supported` |
| `CONTROL_AWB_LOCK` | `auto-whitebalance-lock` | same |
| `CONTROL_AWB_MODE` | `whitebalance` | auto/incandescent/fluorescent/daylight/cloudy-daylight/twilight/shade; OFF→auto |
| `CONTROL_AE_ANTIBANDING_MODE` | `antibanding` | off/50hz/60hz/auto |
| `CONTROL_MODE` + `CONTROL_SCENE_MODE` | `scene-mode` | scene applies only in `USE_SCENE_MODE`, else `auto`; 15 standard names mapped |
| `CONTROL_EFFECT_MODE` | `effect` | none/mono/negative/solarize/sepia/posterize/whiteboard/blackboard/aqua |
| `CONTROL_AF_MODE` | `focus-mode` | auto/macro/continuous-video/continuous-picture/edof; OFF→`infinity` else `fixed` (replaces hardcoded continuous-picture) |
| `CONTROL_AE_TARGET_FPS_RANGE` | `preview-fps-range` | nearest probed pair (HAL1 units = fps×1000) |
| `SCALER_CROP_REGION` | `zoom` | ratio = activeW/cropW → largest probed `zoom-ratios` index ≤ ratio; only if `zoom-supported` |
| `CONTROL_AE_REGIONS` / `CONTROL_AF_REGIONS` | `metering-areas` / `focus-areas` | active-array coords → −1000…1000 relative to crop; weight clamped 1…1000; no regions → `(0,0,0,0,0)`; capped by probed max areas |
| `CONTROL_VIDEO_STABILIZATION_MODE` | `video-stabilization` | only if `…-supported` |
| `JPEG_THUMBNAIL_SIZE` / `_QUALITY` | `jpeg-thumbnail-width/height/quality` | direct |
| (unchanged) `FLASH_MODE`/`AE_MODE` flash, `JPEG_QUALITY`, `JPEG_ORIENTATION`, `AF_TRIGGER` | `flash-mode` etc. | existing logic kept; flash additionally intersected with probed list |

Settings writes are serialized under `mSessionLock` together with the
`configureStreams()` apply path. Apply is verbose: one log line per change with every
mapped value and the HAL `rc`.

### 2.3 Static metadata changes (to re-check against the probe log, §7)

- `AE_LOCK_AVAILABLE` / `AWB_LOCK_AVAILABLE`: FALSE → **TRUE** (runtime still gated by probe).
- Effects: OFF → OFF/MONO/NEGATIVE/SEPIA/POSTERIZE/AQUA. Scenes: DISABLED → DISABLED + 11
  standard scenes. `AVAILABLE_MODES` gains `USE_SCENE_MODE`. (Runtime intersection means
  over-advertising at worst no-ops; narrow after §7.)
- `CONTROL_MAX_REGIONS`: {0,0,0} → **{1,0,1}** (AE, AWB, AF).
- `SCALER_AVAILABLE_MAX_DIGITAL_ZOOM`: 1.0 → **4.0** (correct from probed max ratio, §7).
- `AE_REGIONS`/`AF_REGIONS` added to available request/result key lists.

---

## 3. Prerequisites & safety

- Plug the tablet into power (camera work at low SOC also hits the thermal sag guard).
- TWRP lives in RECOVERY, Beta 2 in BOOT/SYSTEM (normal state). **Never run `adb root`**
  (DEV_NOTES §4). Back up the stock provider binary before replacing it (§5 step 2).
- The module is a single `cc_binary` (73,712 B live at
  `/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420`), so the DEV_NOTES §3
  "fast path" applies: single-module build + TWRP hot-push. It is **not** bootclasspath/APEX,
  so no full `systemimage` is needed for testing.

---

## 4. How to build (GCP VM `aosp-build`)

### 4.1 Start the VM and get its address

If `gcloud` is available (it was **not** on the Pi PATH on 2026-12-03; hostname
`aosp-build` does not resolve there either — get the external IP explicitly):

```bash
gcloud compute instances start aosp-build --zone=europe-west4-a \
  --project=project-871c98ec-7457-43ff-a17
gcloud compute instances describe aosp-build --zone=europe-west4-a \
  --project=project-871c98ec-7457-43ff-a17 \
  --format='get(networkInterfaces[0].accessConfigs[0].natIP)'
```

Fallback without `gcloud` (untested this session; ADC file per OPERATIONS.md §3):
exchange the ADC refresh token for an access token, then call the Compute API
`POST https://compute.googleapis.com/compute/v1/projects/project-871c98ec-7457-43ff-a17/zones/europe-west4-a/instances/aosp-build/start`
and `GET …/instances/aosp-build` for the `natIP` — or start it from the Cloud Console.

SSH (keys present on the Pi: `~/.ssh/aosp_build_ed25519`; `scripts/build-images.sh`
defaults to a different key/hostname, override both):

```bash
VM_IP=<natIP from above>
ssh -i ~/.ssh/aosp_build_ed25519 -o StrictHostKeyChecking=no dsh@$VM_IP 'echo ok'
```

### 4.2 Copy the patched source into the VM tree

```bash
scp -i ~/.ssh/aosp_build_ed25519 \
  patches/device/samsung/universal5420-common/camera/aidl/ExynosAidlCameraProvider.cpp \
  dsh@$VM_IP:~/android/lineage/device/samsung/universal5420-common/camera/aidl/ExynosAidlCameraProvider.cpp
```

(Sanity diff on the VM first if unsure the VM copy matches the repo's pre-patch file:
`diff` against `git -C ~/p600-port show HEAD:patches/…/ExynosAidlCameraProvider.cpp`.)

### 4.3 Build just the module and pull the binary

```bash
ssh -i ~/.ssh/aosp_build_ed25519 dsh@$VM_IP '
  cd ~/android/lineage && export PATH=~/bin:$PATH WITH_ADB_INSECURE=true
  source build/envsetup.sh && lunch lineage_n1awifi-cp2a-userdebug
  m -j24 android.hardware.camera.provider-service.exynos5420
  ls -l out/target/product/n1awifi/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420'
scp -i ~/.ssh/aosp_build_ed25519 \
  dsh@$VM_IP:~/android/lineage/out/target/product/n1awifi/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420 \
  /tmp/camprov.new
sha256sum /tmp/camprov.new   # record this; it differs from the 73712 B Beta 2 binary
```

If compilation fails, the most likely spots are enum-constant spellings
(`ANDROID_CONTROL_AE_LOCK_ON`, scene/effect enums) or `CameraParameters::set/get`
overloads in the trimmed `libcam_client` header — fix in the repo file first, re-copy,
rebuild (single-module rebuilds are ~15–45 s per DEV_NOTES §7).

### 4.4 Stop the VM when done

```bash
gcloud compute instances stop aosp-build --zone=europe-west4-a \
  --project=project-871c98ec-7457-43ff-a17
```

(A stopped VM still bills ~$0.04/h for the disk; a running one much more — DEV_NOTES §7.)

---

## 5. How to flash (TWRP hot-push) and roll back

Exact workflow from DEV_NOTES §1/§3. **Back up the original binary first (step 2).**

```bash
# 1) Android -> TWRP
adb reboot recovery && adb wait-for-recovery
adb shell 'umount /system /system_root /mnt/sys 2>/dev/null || true'
adb shell 'mkdir -p /mnt/sys && mount -t ext4 -o rw /dev/block/mmcblk0p20 /mnt/sys'

# 2) BACK UP the Beta 2 binary (do not skip)
adb pull /mnt/sys/system/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420 \
  /tmp/camprov.beta2.orig
sha256sum /tmp/camprov.beta2.orig

# 3) Push the new binary
adb push /tmp/camprov.new /mnt/sys/system/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420
adb shell 'chmod 0755 /mnt/sys/system/vendor/bin/hw/android.hardware.camera.provider-service.exynos5420 && sync && umount /mnt/sys'
adb shell 'e2fsck -fn /dev/block/mmcblk0p20'

# 4) Clear BCB (mandatory) and boot Android
adb shell 'dd if=/dev/zero of=/dev/block/mmcblk0p11 bs=4096 count=1 && sync'
adb reboot
adb wait-for-device; adb shell 'getprop sys.boot_completed; pidof android.hardware.camera.provider-service.exynos5420'
```

**Rollback** (provider crashes / camera dead / bootloop into TWRP): repeat steps 1–4
pushing `/tmp/camprov.beta2.orig` instead. If Android won't boot at all, this is still
fully recoverable from TWRP; BOOT/SYSTEM partitions are untouched by the rollback.
Confirm rollback needed vs. service-only failure first:
`adb logcat -b crash -d | grep -i camera` and `adb shell service list | grep -i camera`.

---

## 6. How to verify

Record each row **hypothesis → exact change → observed evidence → conclusion**.

### 6.0 Capture the probe (do this first — it gates §7)

```bash
adb logcat -c
adb shell 'am start -a android.media.action.STILL_IMAGE_CAMERA'   # or open Aperture by hand
sleep 5
adb logcat -d -s ExynosAidlCameraProvider | grep -E "HAL1 caps|applyHal1Parameters"
```

Expected: three `HAL1 caps(cam=0)` lines listing EV range/step and every supported list.
Save verbatim output — §7 corrections come from it. Falsified: no `HAL1 caps` lines
(wrong binary pushed, or `get_parameters` returned null → check `pidof` + full logcat).

### 6.1 Objective exposure test (no eyeballing)

Raw-screencap mean-luma (stdlib-only python; validated parser on this device,
2560×1600 fmt=1). Screen must be on with Aperture previewing a static scene:

```bash
adb exec-out screencap | python3 -c "
import sys,struct
d=sys.stdin.buffer.read(); w,h,f=struct.unpack('<III', d[:12]); px=d[12:12+w*h*4]
n=len(px)//4; step=97
m=sum((px[i*4]*299+px[i*4+1]*587+px[i*4+2]*114)//1000 for i in range(0,n,step))/(n//step+1)
print(f'mean_luma={m:.1f}')"
```

Procedure: point the tablet at a fixed, evenly lit scene (do not move it). In Aperture
set EV −2 → measure + log line `ev3=-4 ev1=… -> rc=0`; EV 0 → measure; EV +2 → measure.

| Check | Expected if fix works | Falsified if |
|---|---|---|
| EV compensation | luma strictly increases −2 < 0 < +2 (≈ ×0.5 / ×1 / ×2 relative, clipping aside); each change logs one `applyHal1Parameters … rc=0` | luma unchanged, or no apply log, or `rc!=0` |
| White balance | Incandescent/Daylight visibly shift preview tint (compare screencap RGB means); log shows `wb=…` | no tint shift with `rc=0` (HAL ignores key → note as HAL limitation) |
| AE lock | Lock on, then point at bright window: preview brightness stays; unlock: re-meters | brightness re-meters while locked |
| Tap-to-focus/expose | Tap bright vs dark area: focus ring + exposure re-meters to tapped area; log shows `aeR=1 afR=1` | regions logged but no metering change (check HAL areas format, §9) |
| Pinch/slider zoom | Preview zooms to ~4×; log `zoom=` index rises with crop; photo also zoomed | zoom log moves but image doesn't (HAL zoom needs `setZoom` path check) |
| Scene mode (night) | Night scene brightens/slows preview in dark room; log `scene=night rc=0` | `rc!=0` or no change → trim statics (§7) |
| Effect (mono/sepia) | Preview turns mono/sepia; log `fx=` | as above |
| AF mode (macro/auto) | Close object focuses in macro; log `af=` changes | focus behavior unchanged with rc=0 |
| FPS range (video 30) | Video records; no preview stutter regression | preview drops/stutters after change → restrict fps mapping |
| Front camera | EV/WB work, no crash on switch Rear↔Front↔Rear | crash/hang on switch |

### 6.2 Regression suite (must all stay green, cf. Fix #58/#69)

Rear + front photo capture (full-res JPEG in Gallery), 6 s video record both cameras,
torch on/off, `adb logcat -b crash -d` empty, `dumpsys media.camera | head` sane,
camera close/reopen 3×, `uptime` continuity (no soft reboot).

---

## 7. Second iteration: correct the statics from the probe log

Compare §6.0 output with `buildStaticCharacteristics()` and fix, in the repo file
(then re-copy to VM + rebuild module only):

| Probe field | Static to correct |
|---|---|
| `aeLock=0` / `awbLock=0` | set corresponding `*_LOCK_AVAILABLE` back to FALSE |
| `ratios=N`, max ratio value | `SCALER_AVAILABLE_MAX_DIGITAL_ZOOM` = maxRatio/100 |
| `wb=[…]`, `scene=[…]`, `effect=[…]` | trim `AWB_AVAILABLE_MODES` / scene / effect lists to exactly the probed names |
| `ev range/step` | if HAL1 range×step ≠ ±2 EV, adjust advertised range/step so advertised EV span ≤ HAL capability |
| `focusAreas=0` or `meteringAreas=0` | corresponding `MAX_REGIONS` entry back to 0, drop region keys if both 0 |
| `vstab=1` | optionally advertise `VIDEO_STABILIZATION_MODE_ON` |

Then bake permanently: the VM tree file is already the source of truth after §4.2 —
keep repo `patches/…` copy identical (`diff` both ways). A full `systemimage` release
rebuild is only needed for the next beta, not for this verification loop.

## 8. Recording template (once verified)

Append to FIXES.md as **#74** and to HANDOFF.md (new run entry), each experiment as
**hypothesis → exact change → observed evidence → conclusion**, including: the three
`HAL1 caps` lines, the three EV mean-luma numbers with the apply-log `rc` values, which
§6.1 rows passed/failed, and any §7 static corrections made. Update this file's Status
line to VERIFIED with the date, or mark individual rows falsified here if a control
turns out to be HAL-ignored despite `rc=0`.

## 9. Risks & known limitations

- **First-build compile risk** (enum spellings, trimmed header overloads) — §4.3.
- **`set_parameters()` storms:** an EV slider drag legitimately generates many applies;
  that is the normal API1 pattern, but watch for preview glitches during drag; if the
  Exynos HAL stalls, debounce applies to e.g. ≥50 ms spacing in `processOneRequest`.
- **Areas format `"(0,0,0,0,0)"`** as "no areas" follows the AOSP convention; if the HAL
  rejects it (`rc!=0` on default applies), omit the keys when empty instead
  (`p.remove("metering-areas")`) — decide from the first boot's apply `rc` values.
- **FPS-range apply at configure time** changes a previously untouched HAL default;
  nearest-pair selection should keep (15000,30000), but watch §6.1 FPS row.
- **Scene modes on this HAL can override WB/exposure internally** while active — expected
  HAL1 behavior, not a bug; note it in user-facing docs.
- Front cam gets the same statics (scenes/effects/zoom advertised); runtime intersection
  protects applies, but Aperture may show controls the front ISP silently ignores until
  §7 trims them per-camera (consider splitting statics by `camId` then).

