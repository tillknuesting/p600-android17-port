# HAL Review — Samsung SM-P600 (`n1awifi`) Android 17 Port (2026-12-03)

Static review of the custom/ported HAL code in this repo, cross-checked against live
service health on the tablet (Beta 2 + Fix #73 audio hot-patch). Findings are bugs and
risks for the next build; nothing here was changed by this review.

## Scope & method

| Area | Files reviewed |
|---|---|
| Camera provider (AIDL) | `patches/device/samsung/universal5420-common/camera/aidl/ExynosAidlCameraProvider.cpp` (+ `Android.bp`/`.rc`/`.xml`) |
| Thermal (AIDL V3) | `patches/device/samsung/universal5420-common/thermal/ExynosThermal.cpp` (+ glue) |
| Vibrator (AIDL V2) | `patches/device/samsung/universal5420-common/vibrator/ExynosVibrator.cpp` (+ glue) |
| Light (AIDL V2) | `patches/hardware/samsung/aidl/light/Lights.cpp`, `service.cpp` |
| Consumer IR (AIDL V1) | `patches/device/samsung/universal5420-common/ir/ConsumerIr.cpp` (+ glue) |
| Graphics allocator/HWC support | `hals/gralloc.cpp`, `hals/ExynosMPP.cpp` |
| Audio routing config | `patches/device/samsung/n1a-common/configs/audio/mixer_paths_0.xml` (HAL source itself is upstream `hardware/samsung/audio`; see HANDOFF §12 / Fix #73 for the PCM-device bug) |

Method: full-file manual review per HAL (memory safety, races, leaks, error paths,
AIDL/HIDL contract conformance, sysfs robustness, integer/bounds math), plus live
checks on device (`lshal`, service processes, `dumpsys`, crash buffer).

## Live health snapshot (2026-12-03, uptime ~50 min at first check)

- All custom HAL processes running: camera provider (cameraserver), thermal (root),
  vibrator, light, IR, GNSS 1.0, health 2.1; `logcat -b crash` empty.
- Thermal: `HAL Ready: true`, AIDL V3 connected; sensors plausible
  (CPU/GPU 30 °C current, skin 25 °C, battery 23.6 °C); only **one** cooling device
  exposed to framework (`exynos-cpu-freq`) although the HAL also caps GPU and charger
  internally (see findings).
- Camera: devices 0/1 enumerated and closed cleanly, no provider errors in log.
- Thermal service runs as `user root` in its `.rc` — broader privilege than the other
  HALs (`system`/`cameraserver`); needed today for its sysfs writes, worth narrowing
  with proper `ueventd`/permission rules in a future build.

## Findings

Severity: **High** = can crash, corrupt, hang, or silently break a user-visible feature;
**Medium** = wrong behaviour in realistic edge cases; **Low** = robustness/contract nits
with limited impact.

### Summary counts

| HAL | High | Medium | Low |
|---|---|---|---|
| Camera provider | 8 (+1 suspect) | 12 | 7 |
| Thermal | 2 | 7 | 7 |
| Vibrator | 1 | 3 | 3 |
| Light | 0 | 1 (+1 conditional) | 3 |
| Consumer IR | 2 | 2 | 2 |
| Gralloc | 1 | 4 | 3 |
| ExynosMPP (HWC scaler) | 3 | 6 | 1 group |
| Audio mixer paths | 0 | 3 | 2 |

**Top priority for next build:** camera stream-config validation + teardown UAFs (C-H1…H8),
thermal fail-open sensors and lost severity callbacks (T-H1/H2), gralloc integer overflow
(G-H1), ExynosMPP broken default constructor/destructor deadlock (M-H1/H2), vibrator dropped
completion callbacks (V1), IR silent hardware-failure/PAGE_SIZE truncation (I1/I2).
Common theme across the small HALs: **silent failure** — sysfs/hardware errors are swallowed
and success is reported to the framework (vibrator V2, light L1, IR I2/I3, camera C-M1).

---

## Camera provider — `ExynosAidlCameraProvider.cpp`

Happy path works on hardware; findings concern validation, teardown, and adversarial inputs.

### High

- **C-H1 No stream-config validation** (`:627-699`): any count (incl. 0), duplicate IDs
  (silently overwritten `:647`), zero/negative/odd dimensions, unsupported formats accepted
  with OK. Unchecked `s.width/s.height` reach `w*h` overflow (`:673`), division by `dstH/dstW`
  in `computeAspectCrop()` (`:1050/:1054`, SIGFPE on 0), and `setPictureSize()` (`:874`).
  Fix: whitelist against advertised stream configurations, require >0/even/≤ array size,
  reject duplicates/empty/non-NORMAL mode with `ILLEGAL_ARGUMENT`.
- **C-H2 Integer overflow in frame-size math** (`:511,1099,1106,1133,1174,1181`): plain `int`
  products size libyuv buffers; large dimensions wrap to small allocations that libyuv then
  overruns. Odd sizes also break chroma offsets (`:1101-1109`). Fix: `int64_t` + range checks
  everywhere (pattern already used correctly at `:1028,1047`).
- **C-H3 BLOB/JPEG writer trusts claimed `bufferSize`** (`:1195-1217,1261`): sizes ≤ footer
  size assume 8 MB; footer written at `vaddr+blobBufSize-sizeof(CameraBlob)` with no check
  against the real allocation → OOB write; oversized JPEGs silently truncated yet returned OK.
  Fix: clamp to actual handle size/`kMaxJpegSize`, return buffer ERROR on overflow.
- **C-H4 Buffer-cache UAF vs worker thread** (`:635,710-712,1396-1422`): queued requests hold
  raw `native_handle_t*`; `configureStreams`/cache-eviction `unregisterBuffer`+close/delete
  handles the worker may be copying into. Fix: drain queue before cache clear; refcount handles.
- **C-H5 Close path leaks fences, drops queued requests** (`:741-744,968-975,1221-1235`):
  dup'd acquire fences only closed in `processOneRequest`; worker exits on `mClosed` with a
  non-empty queue (fds leak for the life of the `shutdown critical` service, no error results);
  `mClosed` checked before enqueue, so requests can land after worker exit and never process.
  Fix: RAII fences, re-check closed under lock at enqueue, drain with error results.
- **C-H6 HAL1 callbacks/preview window never unregistered** (`:586-593,968-989`): teardown
  doesn't null callbacks/window before `release()`/`close()`, then frees window buffers;
  late HAL1 callbacks touch freed state via raw `this`. Fix: null them first; gate callbacks
  on an atomic lifetime flag.
- **C-H7 Preview-window ops dereference unchecked pointers** (`:488-550`): `pw_enqueue/cancel`
  deref `*buffer` without null check; `pw_dequeue`/`pw_get_min_undequeued` write through
  unchecked out-params; `pw->alloc` used unchecked (`:459`). Fix: validate, return `-EINVAL`.
- **C-H8 Unsynchronized shared state** (`:732-735,1007-1010,1304-1312`): `mLastSettings`
  vector mutated lock-free from binder threads; `sDataCb` can pair new `mPreviewW` with old
  `mPreviewH`; `mFlashMode` `std::string` raced between worker and binder (heap corruption).
  Fix: one lock/atomic snapshots for all three.
- **C-H9 (suspect, verify) ION `request_memory` cookie aliasing** (`:586-589`, incl.
  `../ExynosIonMem.h` not in repo): if the HAL passes the `set_callbacks` cookie (`this`)
  through to `get_memory`, and Samsung's contract writes the ION fd through `*(int*)user`
  (see FIXES.md), the first allocation overwrites the session vtable. Works today, so the
  HAL presumably passes something else — confirm the contract in the HAL1 source.

### Medium

- **C-M1 HAL1 failures swallowed** (`:884,895-897,1326-1333,1572-1575`): configure returns OK
  when `set_parameters`/`start_preview` fail (requests then time out); all open failures map
  to `INTERNAL_ERROR`. Propagate at configure; map `-EBUSY/-ENODEV`.
- **C-M2 `flush()` returns early** (`:759-775`): 500 ms poll then OK even mid-JPEG-wait;
  requests complete later, breaking the flush contract. Block until queue empty + worker idle.
- **C-M3 `fillYuvBuffer` false success** (`:1064-1149`): unhandled layouts write nothing but
  return true → stale gralloc contents delivered as a valid frame. Return false if no branch ran.
- **C-M4 Hardcoded RGBA stride** (`:1165-1166`): assumes gralloc.exynos5 pitch; over/under-
  writes on any other allocator. Read the real stride from the handle.
- **C-M5 Conflicting cameras not enforced** (`:1550-1581,1671`): cost/conflict declared but
  two sessions can drive one FIMC-IS; `gCameraHwLock` held only across `open()`. Track active
  session, return `CAMERA_IN_USE`.
- **C-M6 Exceptions escape C/binder boundaries** (no `try/catch` in file): allocations on HAL
  callback threads (`:1014,1032`) and uncapped `rawSettings.resize(fmqSettingsSize)` (`:723`)
  can `std::terminate` the provider. Cap FMQ size; catch-all in callbacks/worker.
- **C-M7 Preview-window frees dequeued buffers** (`:446-470,494`): `set_buffer_count` frees
  all slots (incl. dequeued, invalidating handed-out pointers), count unbounded, alloc
  failure leaves half-populated slots active.
- **C-M8 Requests unvalidated** (`:701-756,1402-1421`): unknown streamIds become 0-sized
  default streams (feeds C-H1 div-by-zero); null imports counted submitted; `inputBuffer`
  ignored and never returned; empty output lists accepted.
- **C-M9 Fake/swallowed results** (`:992-1000,1381-1479`): HAL `CAMERA_MSG_ERROR` never becomes
  `ERROR_DEVICE`; `mAfFocused` written never read; AE/AWB/AF/flash hardcoded converged/ready;
  shutter sent before fill success; `sendErrorResult` uses `partialResult=0` (contract: 1).
- **C-M10 Fence hygiene** (`:741-744,1240-1241`): `dup()` failure treated as no-fence;
  `sync_wait` result ignored → unsynchronized writes or 1 s stalls per buffer.
- **C-M11 Bring-up masks failure** (`:1620-1634,1706-1713`): `gralloc_open()` unchecked;
  HAL1 load failure still registers a healthy provider with 0 cameras.
- **C-M12 Torch contract** (`:1590-1596,1640-1644`): sysfs write unchecked (silent OK on
  SELinux denial), no in-use check, provider callback stored but never used for
  `torchModeStatusChange`.

### Low

- Fallback frame copy assumes NV21 for any format (NV12 channel-swap/over-read `:505-521`),
  strides unchecked, memcpy under window lock; `isStreamCombinationSupported` always true
  (`:1558` — must share logic with C-H1 fix); FMQ `isValid()` never checked (`:563,605`);
  unbounded request queue vs advertised depth 4 (`:747`); lax `atoi` device-name parsing
  (`:1663`); missing direct includes (`<unistd.h>` etc.); `main()` returns `EXIT_FAILURE`
  after clean join (`:1714`); `-Wno-unused-*` in `Android.bp` hides dead state.
- *Verified correct:* metadata structure validation + FMQ/inline fallback both directions;
  idempotent `close()` with sane HAL1 teardown order and non-hanging CVs; symmetric
  buffer import/unregister on non-racy paths; length-checked preview copy and 64-bit
  aspect-crop math; JPEG copy clamping; VINTF/.rc/registration naming consistent.

---

## Thermal — `ExynosThermal.cpp`

### High

- **T-H1 `getTemperatures()` consumes severity transitions** (`:299-315,519-523`): getters call
  `pollOnceLocked(false)` and discard the `PollResult`, but the poll mutates
  `mCurTemps[].throttlingStatus`; a transition observed by a getter is never delivered via
  `notifyThrottling` (framework can permanently miss CRITICAL/SHUTDOWN). Fix: getters read
  cached state only, or dispatch callbacks from every poll path.
- **T-H2 Sensor failures are fail-open** (`:213-215,493-497,536,550,562`): NaN temperature →
  severity NONE → governor restores full 1.9 GHz/GPU-unlocked/100 % charge *because* a sensor
  broke; voltage guard likewise treats missing readings (`-1`) as recovered, silently
  disabling the brownout guard. Fix: retain previous severity on NaN, escalate after repeated
  CPU-sensor failures; treat unknown voltage as hold-current-level.

### Medium

- **T-M1 Unit auto-detection misreads sysfs** (`:140,149-176`): millidegree ABIs guessed via
  `v > 1000` → a 0.1 °C cold reading reports 100 °C (spurious GPU SHUTDOWN); thermal_zone
  fallback has **no range check** (500 °C flows through); discontinuities at the 2000 boundary.
  Fix: hard-code documented units per node + uniform −20…150 °C range check.
- **T-M2 Reported cooling levels don't reflect applied state** (`:617-627`): levels derived
  from target severity, not `mApplied*` — screen-off/voltage caps report level 0, and failed
  sysfs writes still raise levels and fire `notifyCoolingDeviceChanged`.
- **T-M3 No binder-death handling** (`:687-689,650,665`): dead callbacks leak for process
  lifetime; transactions to dead objects on every change. Fix: `linkToDeath` + prune on
  `STATUS_DEAD_OBJECT`.
- **T-M4 Applied limits cached, never read back** (`:592-615`): external resets of
  `cpufreq_max_limit` etc. (resume/hotplug/init) permanently defeat caps until target changes
  — worst for the overnight screen-off charging guard. Fix: read back per poll or re-assert.
- **T-M5 No limit restoration on exit** (`:263-281,712`): destructor unreachable
  (`joinThreadPool` never returns); a dead HAL can leave 250 MHz + charging paused forever.
  Fix: SIGTERM/atexit best-effort restore; init restart partially mitigates.
- **T-M6 `vrThrottlingThreshold` unset (= 0.0 °C)** (`:418-425`): framework sees VR threshold
  permanently exceeded. Fix: set NaN.
- **T-M7 Burst tolerance is sample-count based** (`:507-517`): AIDL getter polls burn the
  “6 s” allowance instantly; one cool sample resets progress (50 %-duty oscillation never
  escalates); counter shared across severity levels. Fix: `steady_clock` timestamps, monitor
  thread only.

### Low

- Duplicate-callback check ignores type/filter (same callback can't register twice,
  `:376-442`); registration snapshot can arrive out of order vs change notifications
  (`:373-453`); `isScreenOff()` uses `atoi` (garbage → screen-off, read-fail → screen-on,
  `:183`); partial `strtol` parses accepted; all sysfs I/O under `mStateLock` incl. unrelated
  nodes on getter polls; voltage-guard L2 latches until charging (OR-entry/AND-exit,
  `:544-557`); service runs as `user root` (`.rc:4`, also noted in live snapshot).
- *Verified correct:* hysteresis algorithm and threshold tables vs AIDL V3 contract; lock
  discipline (callbacks always outside locks, from copies); write-retry via `mApplied*` only
  on success; callback registration error contract + initial snapshots; `CLOCK_MONOTONIC`
  sleep really is suspend-safe (0 wakeups, no wakelocks); bp/.rc/.xml/registration consistent.

---

## Vibrator — `ExynosVibrator.cpp`

- **V1 (High) `onComplete` dropped on cancel** (`:86-96,295-313`): `off()` destroys the pending
  callback and the worker skips it when cancelled, violating the AIDL contract (“onComplete
  should still be called”); framework waiters stall to their fallback timeout. Also hit via
  `on(timeoutMs<=0)`. Fix: fire callback exactly once on completion *and* cancellation.
- **V2 (Medium) Buffered sysfs writes report success early** (`:39-51`): no flush/close before
  `good()` check; several callers ignore results entirely incl. `off()`'s stop write (motor can
  run to expiry) and the constructor PWM write. No `errno` logging.
- **V3 (Medium) Durations silently truncated to 10 s** (`:34,101`): longer one-shots stop early
  with completion fired. Fix: chunk via existing segment machinery.
- **V4 (Medium) Failed `on()`/`perform()` orphans previous vibration** (`:103-108,174-180`):
  generation bumped before the enable write; on write failure the old pulse runs untracked.
- **V5–V7 (Low):** NaN amplitude passes validation into `pwm_value` (`:207-213`); segment timing
  measured from worker pickup, not trigger (gaps stretch); I/O under `mMutex`, callback status
  ignored, `.rc` boot-time `chown` races `class hal` start (early writes can EACCES).
- *Verified correct:* capability mask matches implementation; unsupported ops return
  `EX_UNSUPPORTED_OPERATION`; generation counter prevents stale segment triggers; callback
  invoked lock-free; RAII fds; bounded PWM math for finite inputs.

---

## Light — `Lights.cpp` (+ `service.cpp`)

Caveat: `Lights.h`/`samsung_lights.h` are upstream `hardware/samsung` headers not in this
repo, so node macros/active `#ifdef`s could not be verified from the patches alone (per
FIXES #56 this device uses panel + touchkey nodes; SM-P600 has no notification LED).

- **Li1 (Medium) Sysfs writes fully unchecked, always OK** (`Lights.cpp:25-29,55-71`):
  `set()` never checks open/write, file has no logging, `setLightState()` returns `ok()`
  unconditionally — wrong path/SELinux denial looks like a healthy HAL that never changes
  brightness. Fix: check after flush, `ALOGE` path + `errno`.
- **Li2 (Low here, Medium if LED enabled) LED arbitration inverts priority** (`:119-141`):
  Notifications > Attention > Battery (AOSP: attention wins); attention color forced blue
  (HARDWARE) or zeroed (NONE) so solid attention can never light.
- **Li3 (Low, conditional) `calibrateColor` channel bleed** (`:159-166`): no per-channel
  clamp to 255 if `LED_ADJUSTMENT_* > 1` in the (missing) device header.
- **Li4 (Low) `max_brightness` re-read per call** (`:74,78`): extra sysfs read on every
  brightness-ramp step; a 0 read would pin brightness to 0. Cache it; treat 0 as failure → 255.
- *Verified correct:* unknown IDs → `EX_UNSUPPORTED_OPERATION`; `rgbToBrightness` cannot
  overflow; LED state lock placement safe; RAII fds.

---

## Consumer IR — `ConsumerIr.cpp`

- **I1 (High, confirm driver) Payload can exceed sysfs PAGE_SIZE store** (`:39,62-74`):
  1000-entry patterns serialize to 5–7 KB; 3.4-era sysfs flushes `store()` in ≤ 4096-byte
  chunks, splitting mid-number → garbled/partial IR codes (long A/C codes are the victims).
  Fix: cap by payload bytes (< 4096), reject above.
- **I2 (High) Hardware result ignored** (`:80-86`): `ir_send_result` read and logged but
  `ok()` returned even for `"0"`/unreadable — apps believe failed emissions happened.
  (Also confirm the driver resets/blocks on the result node, else this can read a stale `"1"`.)
- **I3 (Medium) Invalid patterns silently mangled** (`:65-71`): >1000 entries truncated and
  transmitted as a wrong code with OK status; non-positive durations rewritten to 1 µs.
  Fix: reject with `EX_ILLEGAL_ARGUMENT`.
- **I4 (Medium) No per-entry/total duration bounds** (`:66-71,96`): entries beyond the FPGA's
  ~65535-cycle conversion wrap; total emission unbounded while blocking the HAL's single
  binder thread. Fix: bound per frequency + total; allow a second binder thread.
- **I5–I6 (Low):** advertised 20–60 kHz vs documented 30–60 kHz hardware band (`:34-48`);
  `EX_SERVICE_SPECIFIC` discards `errno` (`:77`, use `fromServiceSpecificError(-errno)`);
  empty pattern returns OK.
- *Verified correct:* carrier range enforced; payload built before `mTxLock`, write+ack
  serialized under it; RAII file I/O; registration failure exits nonzero.

---

## Gralloc — `hals/gralloc.cpp`

- **G-H1 (High) Integer overflow in all size math** (`:224,231,246,250,311,315,388-453`;
  only guard `w/h > 0` at `:514`): 32-bit products (`w*h`, `bpr*vstride`, `stride*h*3/2`)
  wrap to small ION allocations that GPU/HWC then overrun — classic gralloc CVE shape.
  Fix: `uint64_t` + overflow checks / dimension caps before `ion_alloc_fd`.
- **G-M1 Framework YUV undersized for odd heights** (`:308-315`): chroma budgeted with
  truncating `h/2` math; odd heights under-allocate (256 B slack only masks small strides).
- **G-M2 `IMPLEMENTATION_DEFINED` lacks a default mapping** (`:348-361,457-459`): usage combos
  outside ZSL/texture/encoder return `-EINVAL`. Add a concrete-format default.
- **G-M3 (conditional `USES_EXYNOS_CRC_BUFFER_ALLOC`) CRC alloc error mishandled** (`:276-294`):
  handle built with possibly −1 `fd1`, then whole RGB allocation failed by `return err`.
- **G-M4 Error masking in `gralloc_alloc`** (`:529-535`): any RGB failure retried as YUV, so
  ION OOM surfaces as `-EINVAL`. Only fall through on `-EINVAL`.
- **G-L1–L3 (Low):** AFBC `w/16` truncation + dropped padding (`:242-252`, relies on external
  alignment guarantee); `gralloc_device_open` unchecked `malloc`, racy shared `ionfd`, silent
  `ion_open` failure (`:594-610`); S10B luma-vstride inconsistency between two formats
  (`:444` vs `:453`); `validateBufferSize/getTransportSize = NULL` (forged handles unvalidated
  unless the external mapper wrapper covers it).
- *Verified correct:* multi-plane error cleanup closes fds in reverse order; `gralloc_free`
  unmaps/closes everything; even-height YUV sizing; protected-usage heap selection.

---

## ExynosMPP (HWC scaler) — `hals/ExynosMPP.cpp`

- **M-H1 (High) Default constructor does not initialize `this`** (`:48-51`):
  `ExynosMPP() { ExynosMPP(NULL, 0); }` builds/destroys a temporary; members (`mDisplay`,
  `mGscHandle`, `mDstBuffers`, `mBufferFreeThread`) stay uninitialized and the destructor
  dereferences/deletes them. Fix: delegating constructor.
- **M-H2 (High) Destructor deadlock + leaked GSC handle** (`:85-92,1490-1502`): buffer-free
  thread waits on `mCondition` forever; destructor sets `mRunning=false` and joins without
  signalling → hang; GSC handle/buffers/fences also never released. Fix: broadcast before
  join, check `mRunning` in wait loop, release resources.
- **M-H3 (High) Unchecked `dynamicCast` dereferences throughout** (`:222-380,444-960,1263+`):
  one null check, then repeated derefs in capability, setup, and M2M paths (incl. still-NULL
  buffer slots) — a null/non-gralloc handle crashes HWC. Fix: check every cast.
- **M-M1 Downscale test inconsistent/stub-poisoned** (`:181-186,322,384`): ratio stub returns
  0/0; M2M path's `>=` then rejects **all** M2M processing (`0>=0`); OTF uses `>`. Fix: guard 0
  and unify comparison.
- **M-M2 `visibleWidth` size_t wrap** (`:34-46`): fully off-screen frame → negative width →
  huge `size_t`. Clamp at 0.
- **M-M3 Fence-fd leaks on `processM2M` error path** (`:935-1103`): mid/dst acquire fences and
  first-pass release fence not closed by `err_alloc`.
- **M-M4 `free()`/`cleanupOTF` discard live fences/buffers** (`:128-137,1188-1197`): arrays
  memset/`-1` without close/free; unchecked `mDisplay` derefs. `cleanupM2M` shows the pattern.
- **M-M5 `MppFactory`/`libmpp` lifecycle leaks** (`:1401-1449,119,1177`): fresh `new` per
  `createMPP`, deletes missing or without nulling, wrappers dereference `libmpp` unchecked.
- **M-M6 (verify caller, not in repo) Buffer rotation never advances in-file** (`:900,1036-1050`):
  success path never increments `mCurrentBuf` nor stores dst release fence — if `ExynosDisplay`
  doesn't either, every frame reuses buffer 0 unfenced.
- **M-L1 (Low group):** `setCSCProperty` results overwritten unchecked (`:1000,1024`); float→
  unsigned crop casts can underflow (`:438-447`); `AVAILABLE_GSC_UNITS[mIndex]` unbounded
  (`:101,530,981`); premultiplied-blending flag inverted between source/destination setup
  (`:476` vs `:687` — confirm libmpp semantics); `cleanupM2M` frees after sync timeout.
- *Verified correct:* scale/crop/stride bounds in `isProcessingSupported` are thorough;
  fence close on realloc; `cleanupM2M` deferred-free pattern; OTF format list ⊆ M2M list.

---

## Audio mixer paths — `mixer_paths_0.xml`

(Audio HAL source is upstream; its PCM-device bug is Fix #73 / HANDOFF §12. XML itself parses
cleanly, all 40 path definitions are unique and every nested reference resolves.)

- **A-M1 Voice downlink depends on mic-path application order** (`:177-180,254-283`):
  `voice-speaker`/`voice-headphones` set volumes on CP inputs (SPKOUT Input 3 / HPOUT Input 2)
  that the `verb-normal` chain disconnects; the CP connect only happens because the mic path
  separately applies `verb-voicecall` — apply output after input and downlink is muted.
  Fix: `voice-*` output paths should include `verb-voicecall`/ASRC selectors themselves.
- **A-M2 All capture forces the voice-call verb** (`:195-214,386-405`): every mic path sets
  `AIF2 Mode = Slave` and routes the (nonexistent on this Wi-Fi tablet) cellular ASRC2
  interface, including camcorder/voice-recorder. Fix: `verb-normal`-based AP recording paths.
- **A-M3 Stereo/sub-mic capture is dead** (`:60-67,140-164`): `channel-right`/`channel-stereo`
  defined but referenced by no path; sub/3rd mic switches never enabled, `LHPF2` never
  sourced — `camcorder-mic` records mono `IN1L` duplicated to both channels despite the
  stereo intent. Fix: route camcorder through `channel-stereo` per mic wiring, or delete.
- **A-L1 22 path-only controls missing from the init block**: `audio_route_reset` never
  restores them (notably `AIF1TX* Input 1` — mic stays routed after recording — `AIF2 Mode`,
  DRE switches, `Output Compensation Switch` set by `headphones` and never cleared,
  mic/digital volumes). Add defaults.
- **A-L2 Dead/placeholder routing**: VPS/`HPOUT2` routed but never enabled; earpiece paths
  alias full-volume speaker (voice apps selecting earpiece get speaker gain 127);
  `loopback-aec` commented out (no AEC reference if the HAL requests it); no unprefixed
  `bt-sco-*-wb` path names (unverifiable without HAL source).
- *Verified correct:* XML structure and reference integrity (machine-checked); L/R gains
  symmetric everywhere; main vs headset mic consistently `IN1L`/`IN1R` via `LHPF1`; current
  speaker/mic gains and direct `AIF1RX→SPKOUT` routing are hardware-verified (Fixes 67/73).

---

## Not reviewed / out of scope

- Upstream HAL sources not in this repo (Samsung audio HAL C code, `hardware/samsung` light
  headers, `gralloc_priv.h`, `ExynosMPP.h`, `libmpp`, camera HAL1): findings depending on
  them are marked “verify” above (C-H9, M-M6, Li3, I1/I2 driver semantics, G-lows).
- Framework/module patches (`patches/frameworks/…`, `patches/packages/…`, `init-patches/`)
  and the Codec2 buffer patch — not HALs; now covered separately in
  [PATCHES_REVIEW.md](PATCHES_REVIEW.md).
- No dynamic fuzzing/ASan run (no build machine); severity is by code inspection + the live
  health snapshot above. Recommended first dynamic checks on the next build: camera CTS/VTS
  (`VtsHalCameraProvider`), thermal VTS, and a gralloc allocation-size fuzz via
  `gralloc` VTS to confirm G-H1/C-H1/C-H2 fixes.

---

## Appendix A — Verification status (checked against source 2026-12-03)

Every High finding and the load-bearing Mediums were re-read at the cited lines by a second
pass. Statuses: **CONFIRMED** = the defective code is exactly as described (quote/check
yourself with the given command); **CONDITIONAL** = real only if a stated external condition
holds; **UNVERIFIABLE-IN-REPO** = depends on code not in this repo (named); no finding was
refuted outright. “Confirm it” steps are written so the fixing LLM can re-derive each bug
before touching code.

### Instructions for the fixing LLM (read first)

1. Re-run the “Confirm it” command for a finding before fixing it; if the code no longer
   matches, the finding is stale — mark it, don't force the fix.
2. Fix in this order: memory-safety (C-H1…H8, G-H1, M-H3) → safety-of-throttling (T-H2) →
   framework-visible contract losses (T-H1, V1, I2) → lifecycle (M-H1/H2, T-M3/M5) → the rest.
3. Do not “clean up” areas listed as *Verified correct* — they were checked and are load-bearing
   (e.g. thermal hysteresis, camera metadata validation, vibrator generation counter).
4. After each HAL's fixes, run its VTS if present (`VtsHalCameraProvider`,
   `VtsHalThermalTargetTest`, `VtsHalVibratorTargetTest`, `VtsHalLightTargetTest`) plus the
   runtime smoke in the finding; for gralloc/MPP use the HWC/gralloc VTS and a boot + rotation
   + video-playback pass. On this kernel, also re-run the acoustic mic-loopback test from
   HANDOFF §12 after any audio-adjacent change — AudioFlinger activity alone proves nothing.

### Camera (`ExynosAidlCameraProvider.cpp`)

| ID | Status | Exact problem (input → path → outcome) | Confirm it |
|---|---|---|---|
| C-H1 | CONFIRMED | `configureStreams` stores every stream unchecked (`mStreams[s.id]=s`, `:647`), picks picture size straight from BLOB stream (`:671`), returns OK always (`:699`). A stream with `width=0`/negative/odd or a duplicate id propagates into size math and HAL1 params. | `sed -n '627,699p' $F` — note absence of any validation/rejection. Runtime: VTS `ConfigureStreams` invalid-config cases. |
| C-H2 | CONFIRMED | Frame buffers sized with `int` products, e.g. fallback `std::vector<uint8_t> tmp(pw->width * pw->height * 3 / 2)` (`:511`), `i420Dst(dstW*dstH*3/2)` (`:1099`). `dstW/dstH` are client stream dims (C-H1), so e.g. 50000×50000 wraps 32-bit and libyuv writes past the vector. Div-by-zero in `computeAspectCrop` needs a negative dimension pairing (`dstH=0,dstW<0` etc. — reachable because nothing rejects ≤0). | `grep -n 'dstW \* dstH\|width \* pw->height'`; unit-test `computeAspectCrop(1920,1080,-4,0,…)` → SIGFPE. |
| C-H3 | CONFIRMED | `fillBlobBuffer`: `blobBufSize <= sizeof(CameraBlob)` → **assumes 8 MB** (`:1197`); footer memcpy at `vaddr + blobBufSize − sizeof(CameraBlob)` (`:1212`) with no check vs the handle's real size; truncated JPEG returns `true`. | `sed -n '1195,1217p' $F`. Runtime: configure BLOB with `bufferSize` < actual JPEG and a small buffer; expect corrupted footer/OOB instead of ERROR. |
| C-H4 | CONFIRMED | `clearAllCachedBuffersLocked()` (from `configureStreams :635`) and cache eviction (`:710`) close/delete handles while `processOneRequest` copies into raw `PendingBuf.handle` without holding `mBufCacheLock` for the copy. | `grep -n 'mBufCacheLock' $F` — check no fill path holds it across `fill*Buffer()`; TSan/ASan reconfigure-during-capture loop reproduces. |
| C-H5 | CONFIRMED | Worker loop `if (mClosed.load()) break;` before draining (`:1226`); fences closed only in `processOneRequest` (`:1240`); `mClosed` pre-check at `:706` races enqueue. Queued-at-close requests leak fence fds and get no result. | `sed -n '1221,1245p' $F`; count `/proc/<provider-pid>/fd` across open→submit→close cycles. |
| C-H6 | CONFIRMED | `closeInternal` (`:968-989`) never calls `set_callbacks(…, nullptr)`/`set_preview_window(…, nullptr)` before `release()`/`close()` + `mWin.freeAll()`; callbacks registered at `:586-593` with raw `this`. | `grep -n 'set_callbacks\|set_preview_window' $F` — exactly one (registration) site each. |
| C-H7 | CONFIRMED | `pw_enqueue/pw_cancel`: fallback branch null-checks `buffer`, the slot loop right after dereferences `*buffer` unconditionally (`:527,:539` as reviewed); `pw_get_min_undequeued` writes `*count` unchecked; `pw->alloc->alloc` unchecked (`:459`). | `sed -n '455,470p;502,550p' $F`. |
| C-H8 | CONFIRMED | `mLastSettings = rawSettings` with no lock (`:733`); `sDataCb` reads `mPreviewW/H` pair (`:1010`) vs writes in configure (`:691`); `mFlashMode` string assigned in worker (`:1305`), read via `c_str()` under a *different* lock path in `applyHal1ParametersLocked`. `mSessionLock` uses are only at `:629,978,1256,1310,1324,1339,1355,1405` — none covers these three. | `grep -n 'mSessionLock\|mLastSettings\|mFlashMode' $F`; TSan build flags all three. |
| C-H9 | UNVERIFIABLE-IN-REPO | `set_callbacks(…, &exynos_cam::ion_request_memory, this)` (`:586-589`): HAL1 `get_memory(fd,size,n,user)` receives `user==this`. Harmful **only if** Samsung's `ion_request_memory` writes the fd through `*(int*)user` (per FIXES.md's note on this device's contract) — then it overwrites the session vtable. Works on hardware today, so likely the HAL passes a different cookie internally. | Read `ExynosIonMem.{h,cpp}` + the HAL1 `get_memory` call site in the full build tree (not in this repo). If cookie==user and it writes through: real. Else delete this finding. |
| C-M1…M12 | CONFIRMED (spot-checked M1,M2,M3,M9,M12) | e.g. `flush()` polls 50×10 ms then `return ok()` regardless (`:759-775`); `fillYuvBuffer` ends `unlock; return true;` after possibly writing nothing (`:1146-1148`); torch `f << …` with no post-write check (`:1590-1596`). | `sed -n` the cited lines per finding; VTS flush/error-path cases. |

### Thermal (`ExynosThermal.cpp`)

| ID | Status | Exact problem | Confirm it |
|---|---|---|---|
| T-H1 | CONFIRMED | `getTemperatures{,WithType}` hold `mStateLock`, call `pollOnceLocked(false)`, discard result (`:299-315`). That poll sets `mCurTemps[i].throttlingStatus = next` (`:520`) and only the monitor loop dispatches `changedTemps`. Transition first seen by a getter ⇒ callback lost forever. | `sed -n '296,318p;515,530p' $F`. Runtime: heat SoC across a threshold while spamming `dumpsys thermalservice`; check framework never logs the status change. |
| T-H2 | CONFIRMED | `if (std::isnan(tempC)) return ThrottlingSeverity::NONE;` (`:215`) bypasses hysteresis; all-sensors-NaN ⇒ `maxSevIdx=0` ⇒ writes `{1900000,0,100}`. Volt guard: `recoverCrit=(battSoc<0\|\|>=11)&&(battMv<0\|\|>=3550)` (`:550`) — missing readings count as recovered. | `sed -n '210,218p;544,565p' $F`. Runtime (root shell/TWRP): bind-mount an unreadable file over a TMU node → watch caps lift. |
| T-M1 | CONFIRMED | thermal_zone fallback `return (v > 1000) ? v/1000 : (float)v;` with **no range check** (`:152`); hwmon same heuristic inside a −20…150 window (`:162-164`) so raw `100` (=0.1 °C milli) passes as 100 °C; `readTenthC` `abs(v) > 2000` discontinuity (`:176`). | `sed -n '135,180p' $F`; feed the three reader functions 100/500/1999/2001 in a unit test. |
| T-M2 | CONFIRMED | `newCpuLv = maxSevIdx; newBattLv = (100-target.siopLevel)/10;` then levels stored + `cdevChanged=true` if `changed \|\| level differs` (`:617-627`) — independent of whether each `writeSysfs` succeeded (only `mApplied*` tracks that, `:593-615`) and blind to screen-off/voltage caps. | `sed -n '592,630p' $F`; compare `dumpsys thermalservice` cooling values while screen-off cap is active (level stays 0). |
| T-M3 | CONFIRMED | No death recipient anywhere: `grep linkToDeath` → no matches; notify return values discarded. | `grep -n 'linkToDeath\|DeathRecipient' $F` (expect: none). |
| T-M4 | CONFIRMED | Writes gated only on `target != mApplied*` (`:593,601,609`); actuator nodes never read back anywhere in the file. | `grep -n 'readTrimmed(kCpuMaxLimitPath\|kGpuMaxLockPath\|kBattSiopPath' $F` (expect: writes only). Runtime: echo 1900000 into `cpufreq_max_limit` while capped → stays uncapped. |
| T-M5 | CONFIRMED | Destructor only joins thread (`:278-281`); `main` ends in `ABinderProcess_joinThreadPool()` (`:712`) so it never runs; no signal/atexit restore. | `sed -n '260,285p;705,714p' $F`; `kill -9` the HAL while throttled (scratch build) → caps persist. |
| T-M6 | CONFIRMED | `makeThreshold` sets type/name/hot/cold only (`:418-425`); AIDL `vrThrottlingThreshold` therefore 0.0f, not NaN. | `sed -n '418,425p' $F`; `dumpsys thermalservice` threshold dump. |
| T-M7 | CONFIRMED | Burst counters increment per *sample* (`:507-517`), samples also come from getters (T-H1), single cool sample zeroes the counter, counter shared LIGHT/MODERATE. | `sed -n '505,520p' $F` + T-H1's getter path. |
| T-Lows | CONFIRMED (code-visible) | `atoi` in `isScreenOff` (`:183`), partial `strtol` acceptance, duplicate-callback keying, root user in `.rc:4` (`cat …/thermal/*.rc` → `user root`). | Cited lines. |

### Vibrator / Light / IR

| ID | Status | Exact problem | Confirm it |
|---|---|---|---|
| V1 | CONFIRMED | `off()`: `mJob = {};` destroys stored callback (`:91`); worker: `if (!canceled && job.callback) cb->onComplete();` (`:309`). No path fires it on cancel — direct AIDL contract quote in the finding. | `sed -n '86,100p;295,313p' ExynosVibrator.cpp`. Runtime: `cmd vibrator_manager` long vibration + cancel, watch framework fallback timeout in logcat. |
| V2 | CONFIRMED | `writeIntNode` checks `ofs.good()` *before* flush/close (`:39-51`); ignored results at constructor/`off()`/PWM writes. | `sed -n '39,51p' …`; make node read-only (TWRP/bind) → `on()` still returns OK. |
| V3 | CONFIRMED | `kMaxTimeoutMs=10000`, `clampedMs=min(timeoutMs,kMax)` (`:34,101`) — silent truncation, no chunking/reject. | Grep as shown; `on(30000)` stops ≈10 s. |
| V5 | CONFIRMED | NaN amplitude: both comparisons false → reaches `lround(clamp(NaN))`. `grep isnan\|isfinite` → none. | Unit-call `setAmplitude(NaN)`. |
| Li1 | CONFIRMED | `set()` is `ofstream file(path); file << value << endl;` — no check/log (`Lights.cpp:25-29`); `setLightState` returns `ok()` unconditionally (`:55-71`). | `sed -n '20,32p;55,71p' Lights.cpp`. |
| Li4 | CONFIRMED-WITH-NUANCE | `max_brightness` re-read every call (`:74`); if the node *returns* 0 (read succeeds), brightness scales to 0; a *failed* read correctly defaults to 255 via `get(…, MAX)`. | `sed -n '30,45p;72,80p' Lights.cpp`. |
| I1 | CONDITIONAL (driver semantics) | Cap is entry-count only: `count=min(size,1000)`, payload `"<freq>,<us>,…"` can be 5–7 KB (`:62-74`). Garbling requires `ice4_fpga.c` `store()` to treat each ≤PAGE_SIZE sysfs flush as a complete command (conventional, but driver source is not in this repo). | Read `drivers/ice4_fpga/ice4_fpga.c` `ir_send_store` in the kernel tree: if it parses per-write without accumulation → CONFIRMED. Runtime: transmit a >4096-byte payload pattern and observe partial emission/`ir_send_result=0`. |
| I2 | CONFIRMED | `ack` read+trimmed, logged, then unconditional `return ScopedAStatus::ok();` (`:80-86`) — even for `"0"` or unreadable (empty) ack. Stale-`"1"` sub-risk is driver-dependent (see I1's check). | `sed -n '75,88p' ConsumerIr.cpp`. |
| I3/I4 | CONFIRMED | `us <= 0 → us = 1` rewrite (`:68`); truncation at 1000 instead of reject (`:65`); no entry/total caps; `ABinderProcess_setThreadPoolMaxThreadCount(0)` (`:96`). | `sed -n '60,100p' ConsumerIr.cpp`. |
| I5 | CONFIRMED | Comment says 30–60 kHz band (`:34-35`) but `kMinFreqHz=20000` (`:36`) and it's advertised via `getCarrierFreqs`. | `sed -n '33,48p' ConsumerIr.cpp`. |

### Gralloc / ExynosMPP / mixer paths

| ID | Status | Exact problem | Confirm it |
|---|---|---|---|
| G-H1 | CONFIRMED | Only guard is `w <= 0 \|\| h <= 0` (`gralloc.cpp:514`); sizes are 32-bit products — BLOB `size = w * h` (`:224`), RGB `bpr=ALIGN(w,16)*bpp; size=bpr*vstride` (`:231-237`), YUV `size=*stride*h*3/2` (`:315`), AFBC `nblocks` (`:246`). On ARM32 `size_t`/`int` wrap ⇒ undersized ION buffer handed to GPU/HWC. | `sed -n '220,255p;305,320p;510,516p' hals/gralloc.cpp`. Unit: call alloc path with w=h=100000 → returned size ≪ w*h*bpp (or negative). |
| G-M1 | CONFIRMED | YV12 `size=(*stride*h)+(ALIGN(*stride/2,16)*h)` (`:311`): two chroma planes need `cs*ceil(h/2)` each ⇒ total chroma `cs*(h+1)` for odd h, code budgets `cs*h`. NV21 `*stride*h*3/2` (`:315`) truncates identically. | Arithmetic check at h=481 vs sum of plane sizes. |
| G-M2/M4 | CONFIRMED | `IMPLEMENTATION_DEFINED` switch has `default: return -EINVAL` (`:348-361` as reviewed); `gralloc_alloc` falls through RGB→YUV on *any* error (`:529-535`), masking `-ENOMEM` as `-EINVAL`. | Cited lines; force ION failure (huge alloc) → observe `-EINVAL`. |
| M-H1 | CONFIRMED | Verbatim: `ExynosMPP::ExynosMPP() { ExynosMPP(NULL, 0); }` (`ExynosMPP.cpp:48-51`) — temporary, not delegation (pre-C++11-style ctor syntax would be `: ExynosMPP(nullptr,0)`). The two-arg ctor (`:53-83`) is what initializes members + spawns the thread, and never runs on `this`. | `sed -n '48,92p' hals/ExynosMPP.cpp`. ASan/valgrind: default-construct + destruct → UB/crash. Check HWC callers for default construction (`grep -rn 'ExynosMPP()' hardware/samsung_slsi/exynos/libhwc*` in full tree) to grade real-world reachability. |
| M-H2 | CONFIRMED | `BufferFreeThread::threadLoop`: inner `while (mFreedBuffers.size() == 0) mCondition.wait(...)` with no `mRunning`/exit check (`:1490-1502` as reviewed); destructor sets `mRunning=false` then `requestExitAndWait()` without signalling `mCondition` (`:85-92`) ⇒ join blocks forever whenever the free list is empty at teardown. `mGscHandle` also never destroyed there. | `sed -n '85,92p;1488,1505p' hals/ExynosMPP.cpp`; unit: construct (2-arg), destruct with empty free list + timeout → hangs pre-fix. |
| M-H3 | CONFIRMED | Pattern `handle = dynamicCast<…>(…)` followed by unconditional deref in capability/setup/M2M paths (one early check at `:224` only). | `grep -n 'dynamicCast' hals/ExynosMPP.cpp` and inspect each use. |
| M-M1 | CONFIRMED | `getDownscaleRatio` body is literally `*downNumerator=0; *downDenominator=0; return -1;` (`:181-186`); M2M check `src_w*downNumerator >= dest_w*downDenominator` (`:384`) ⇒ `0>=0` ⇒ always `-eMPPExeedMaxDownScale`; OTF uses `>` (`:322`). M2M scaling therefore only works if callers bypass this check — verify which path production HWC actually takes. | `sed -n '178,190p;318,325p;380,388p' hals/ExynosMPP.cpp`. |
| M-M2…M5 | CONFIRMED (code-visible) | `visibleWidth` returns `(size_t)(right-left)` unclamped; `err_alloc` closes only array-slot fences; `free()/cleanupOTF` memset without close; `mppFact=new` per create with delete/null mismatches. | Cited line ranges in the findings. |
| M-M6 | UNVERIFIABLE-IN-REPO | Whether `ExynosDisplay` (not in repo) advances `mCurrentBuf`/stores dst fences externally. | Grep the HWC caller in the full tree for `mCurrentBuf++`/`mDstBufFence[`. |
| A-M1…M3 | CONFIRMED (XML-static) | `channel-stereo`/`channel-right` exist (`mixer_paths_0.xml:152,159`) with zero `<path name="…">` *references* to them (only definitions); `Sub Mic Switch` only ever `value="0"` (`:140`); voice paths set Input-3 volumes while `verb-normal` sets those selectors to `None` (`:177-180` vs `:259-282`). | `grep -n 'channel-stereo\|channel-right\|Sub Mic Switch' mixer_paths_0.xml`; parse XML and diff defined vs referenced path names. Runtime A/B needs a voice-call path — on this Wi-Fi-only tablet A-M1/A-M2 are latent (no CP), A-M3 is directly audible: camcorder recording is dual-mono (correlate L/R channels of a stereo recording; identical ⇒ confirmed). |
| A-L1/L2 | CONFIRMED (XML-static) | Controls set in paths but absent from `<initial>` never reset by `audio_route_reset`; earpiece aliases speaker at gain 127. | Diff control names: `grep -o 'ctl name="[^"]*"'` in initial block vs whole file. |

### What “real” means here — honesty box

- **Confirmed-reachable today on this tablet:** T-H2 (any transient TMU read error), T-H1
  (framework polls temperatures routinely), V1/V3 (ordinary cancel/long vibrations), I2
  (any FPGA failure), A-M3 (every camcorder recording), Li1 (any node failure — silent).
- **Confirmed-in-code, needs a hostile/buggy client or rare path to bite:** C-H1…H8, G-H1,
  M-H3 (cameraserver/BufferQueue normally sanitize inputs — defense-in-depth and VTS will
  still catch these), M-H1/M-H2 (only if HWC default-constructs/destroys `ExynosMPP` —
  check callers first), T-M4/M5 (needs external writer or HAL death).
- **Cannot be settled from this repo:** C-H9, I1 (+ I2's stale-ack variant), M-M6, Li3 —
  each names the exact external file to read. Treat them as *verify-first*, not as bugs
  to blindly “fix”.
- Nothing was refuted in the second pass; two findings were **narrowed**: C-H2's SIGFPE
  needs a negative-dimension pairing (the overflow half stands alone), and Li4 only bites
  when the max-brightness node successfully returns 0 (failed reads default correctly).
