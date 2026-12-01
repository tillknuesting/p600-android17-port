/*
 * Android 17 AIDL V3 Thermal HAL + Active SIOP Overheat Protection Governor
 * for Samsung Galaxy Note 10.1 (2014) SM-P600 (Exynos 5420 / n1awifi).
 *
 * Sensors:
 *   - CPU     ("exynos-tmu-cpu"): max of 4 Exynos 5420 TMU channels (/sys/devices/platform/exynos5-tmu/curr_temp)
 *   - GPU     ("exynos-tmu-gpu"): /sys/devices/virtual/hwmon/hwmon0/temp1_input (fallback: TMU max)
 *   - SKIN    ("sec-thermistor"): /sys/devices/platform/sec-thermistor/temperature (chassis/AP thermistor)
 *   - BATTERY ("battery"):        /sys/class/power_supply/battery/temp
 *
 * Hardware cooling actuators (Samsung SIOP replacement):
 *   - CPU freq cap:  /sys/power/cpufreq_max_limit (1900 -> 1600 -> 1300 -> 1000 -> 650 [A7] -> 400 -> 250 MHz)
 *   - GPU freq cap:  /sys/devices/platform/mali.0/dvfs_max_lock (-1 -> 480 -> 420 -> 350 -> 266 -> 177 MHz)
 *   - Charger SIOP:  /sys/class/power_supply/battery/siop_level (100 -> 70 -> 50 -> 30 -> 10 -> 0)
 *   - Kernel TMU failsafe: /sys/class/thermal/thermal_zone0/oneshot_trip_freq ("1400 1000 650 650")
 *
 * Deep-sleep safety:
 *   - Holds ZERO wakelocks.
 *   - Uses CLOCK_MONOTONIC sleep (pauses completely during Linux mem suspend -> 0 wakeups in deep sleep).
 *   - Enforces a screen-off & screen-off+charging CPU/GPU ceiling so unattended background jobs
 *     (e.g. bg-dexopt while charging) cannot overheat the Exynos 5420 or trigger thermal resets.
 */

#define LOG_TAG "ExynosThermalHAL"

#include <aidl/android/hardware/thermal/BnThermal.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::thermal::impl::exynos5420 {

using ndk::ScopedAStatus;

namespace {

constexpr const char* kTmuCurrTempPath   = "/sys/devices/platform/exynos5-tmu/curr_temp";
constexpr const char* kThermalZone0Path  = "/sys/class/thermal/thermal_zone0/temp";
constexpr const char* kHwmonTempPath     = "/sys/devices/virtual/hwmon/hwmon0/temp1_input";
constexpr const char* kSkinThermPath     = "/sys/devices/platform/sec-thermistor/temperature";
constexpr const char* kBattTempPath      = "/sys/class/power_supply/battery/temp";
constexpr const char* kBattStatusPath    = "/sys/class/power_supply/battery/status";
constexpr const char* kBacklightPath     = "/sys/class/backlight/panel/actual_brightness";

constexpr const char* kCpuMaxLimitPath   = "/sys/power/cpufreq_max_limit";
constexpr const char* kGpuMaxLockPath    = "/sys/devices/platform/mali.0/dvfs_max_lock";
constexpr const char* kBattSiopPath      = "/sys/class/power_supply/battery/siop_level";
constexpr const char* kBattCapPath       = "/sys/class/power_supply/battery/capacity";
constexpr const char* kBattVoltPath      = "/sys/class/power_supply/battery/voltage_now";
constexpr const char* kTmuTripFreqPath   = "/sys/class/thermal/thermal_zone0/oneshot_trip_freq";

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kHysteresisC = 3.0f;
constexpr int kNumSeverities = 7;  // NONE..SHUTDOWN

struct SensorSpec {
    TemperatureType type;
    const char* name;
    std::array<float, kNumSeverities> hotThresholds;  // [NONE, LIGHT, MOD, SEV, CRIT, EMERG, SHUTDOWN]
};

// Carefully calibrated for 28nm Exynos 5420 (110C hardware reset) + 2014 Li-ion battery safety.
// Gives real burst headroom (72C CPU LIGHT) while keeping a 10C safety margin below 110C reset.
const std::array<SensorSpec, 4> kSensors = {{
    {TemperatureType::CPU,     "exynos-tmu-cpu", {kNan, 72.0f, 80.0f, 86.0f, 91.0f, 95.0f, 100.0f}},
    {TemperatureType::GPU,     "exynos-tmu-gpu", {kNan, 74.0f, 82.0f, 88.0f, 92.0f, 96.0f, 100.0f}},
    {TemperatureType::SKIN,    "sec-thermistor", {kNan, 40.0f, 44.0f, 48.0f, 52.0f, 56.0f,  60.0f}},
    {TemperatureType::BATTERY, "battery",        {kNan, 38.0f, 41.0f, 44.0f, 47.0f, 51.0f,  55.0f}},
}};

struct MitigationProfile {
    int cpuMaxKhz;   // written to /sys/power/cpufreq_max_limit
    int gpuMaxMhz;   // written to /sys/devices/platform/mali.0/dvfs_max_lock (-1 = unlocked 533 MHz)
    int siopLevel;   // written to /sys/class/power_supply/battery/siop_level (0..100)
};

// Index = ThrottlingSeverity (0=NONE .. 6=SHUTDOWN).
// Note: <= 650000 kHz forces Exynos 5420 bL_switcher onto the cool Cortex-A7 cluster (<0.8W)!
// Note: Mali dvfs_max_lock uses 0 to unlock (shows "-1" when read back), or a DVFS table MHz value.
const std::array<MitigationProfile, kNumSeverities> kMitigation = {{
    {1900000,   0, 100},  // NONE:      Full 1.9 GHz A15, 533 MHz Mali (unlocked), 100% charge rate
    {1600000, 480,  70},  // LIGHT:     1.6 GHz A15, 480 MHz Mali, 70% charge rate
    {1300000, 420,  50},  // MODERATE:  1.3 GHz A15, 420 MHz Mali, 50% charge rate (+ A17 pauses dex2oat)
    {1000000, 350,  30},  // SEVERE:    1.0 GHz A15, 350 MHz Mali, 30% charge rate
    { 650000, 266,  10},  // CRITICAL:  650 MHz Cortex-A7 cluster only, 266 MHz Mali, 10% charge
    { 400000, 177,   0},  // EMERGENCY: 400 MHz Cortex-A7, 177 MHz Mali, 0% (pause charging heat!)
    { 250000, 177,   0},  // SHUTDOWN:  250 MHz Cortex-A7, 177 MHz Mali, 0% (+ Android thermal shutdown)
}};

bool interfacesEqual(const std::shared_ptr<::ndk::ICInterface>& left,
                     const std::shared_ptr<::ndk::ICInterface>& right) {
    if (left == nullptr || right == nullptr || !left->isRemote() || !right->isRemote()) {
        return left == right;
    }
    return left->asBinder() == right->asBinder();
}

bool readTrimmed(const char* path, std::string* out) {
    if (!::android::base::ReadFileToString(path, out)) return false;
    *out = ::android::base::Trim(*out);
    return !out->empty();
}

bool writeSysfs(const char* path, const std::string& val) {
    if (!::android::base::WriteStringToFile(val, path)) {
        ALOGW("Failed writing '%s' to %s: %s", val.c_str(), path, strerror(errno));
        return false;
    }
    return true;
}

float readCpuTempC() {
    std::string s;
    if (readTrimmed(kTmuCurrTempPath, &s)) {
        // Format: "380,350,410,360" (tenths of Celsius across 4 Exynos 5420 TMU channels)
        float maxC = -100.0f;
        bool found = false;
        for (const auto& tok : ::android::base::Split(s, ",")) {
            std::string t = ::android::base::Trim(tok);
            if (t.empty()) continue;
            char* end = nullptr;
            long v = strtol(t.c_str(), &end, 10);
            if (end != t.c_str()) {
                float c = (v > 2000) ? (v / 1000.0f) : (v / 10.0f);
                if (c > -20.0f && c < 150.0f) {
                    if (!found || c > maxC) maxC = c;
                    found = true;
                }
            }
        }
        if (found) return maxC;
    }
    if (readTrimmed(kThermalZone0Path, &s)) {
        char* end = nullptr;
        long v = strtol(s.c_str(), &end, 10);
        if (end != s.c_str()) return (v > 1000) ? (v / 1000.0f) : static_cast<float>(v);
    }
    return kNan;
}

float readGpuTempC(float fallbackCpuC) {
    std::string s;
    if (readTrimmed(kHwmonTempPath, &s)) {
        char* end = nullptr;
        long v = strtol(s.c_str(), &end, 10);
        if (end != s.c_str()) {
            float c = (v > 1000) ? (v / 1000.0f) : static_cast<float>(v);
            if (c > -20.0f && c < 150.0f) return c;
        }
    }
    return fallbackCpuC;
}

float readTenthC(const char* path) {
    std::string s;
    if (readTrimmed(path, &s)) {
        char* end = nullptr;
        long v = strtol(s.c_str(), &end, 10);
        if (end != s.c_str()) {
            float c = (std::abs(v) > 2000) ? (v / 1000.0f) : (v / 10.0f);
            if (c > -30.0f && c < 130.0f) return c;
        }
    }
    return kNan;
}

bool isScreenOff() {
    std::string s;
    if (!readTrimmed(kBacklightPath, &s)) return false;
    return atoi(s.c_str()) == 0;
}

bool isCharging() {
    std::string s;
    if (!readTrimmed(kBattStatusPath, &s)) return false;
    return s == "Charging" || s == "Full";
}

int readBattCapacity() {
    std::string s;
    if (!readTrimmed(kBattCapPath, &s)) return -1;
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    return (end != s.c_str() && v >= 0 && v <= 100) ? static_cast<int>(v) : -1;
}

int readBattVoltageMv() {
    std::string s;
    if (!readTrimmed(kBattVoltPath, &s)) return -1;
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || v <= 0) return -1;
    // Kernel exports microvolts (e.g. 3708000) or millivolts (e.g. 3708)
    return (v > 100000) ? static_cast<int>(v / 1000) : static_cast<int>(v);
}

ThrottlingSeverity computeSeverity(float tempC, ThrottlingSeverity prev,
                                   const std::array<float, kNumSeverities>& thr) {
    if (std::isnan(tempC)) return ThrottlingSeverity::NONE;
    int prevIdx = static_cast<int>(prev);
    int nextIdx = 0;

    // Step up whenever tempC >= threshold[i]
    for (int i = kNumSeverities - 1; i >= 1; --i) {
        if (!std::isnan(thr[i]) && tempC >= thr[i]) {
            nextIdx = i;
            break;
        }
    }
    // Apply hysteresis on step-down so frequencies don't chatter around boundaries
    if (nextIdx < prevIdx) {
        int hold = prevIdx;
        while (hold > nextIdx) {
            if (!std::isnan(thr[hold]) && tempC > (thr[hold] - kHysteresisC)) {
                break;
            }
            hold--;
        }
        nextIdx = hold;
    }
    return static_cast<ThrottlingSeverity>(nextIdx);
}

void monotonicSleepMs(int ms) {
    struct timespec ts{};
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    // CLOCK_MONOTONIC pauses completely during Linux mem suspend (0 wakeups in deep sleep!)
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, &ts) == EINTR) {}
}

}  // namespace

struct ThermalCbEntry {
    std::shared_ptr<IThermalChangedCallback> cb;
    bool hasFilter;
    TemperatureType filterType;
};

struct CdevCbEntry {
    std::shared_ptr<ICoolingDeviceChangedCallback> cb;
    CoolingType filterType;
};

class ExynosThermal : public BnThermal {
  public:
    ExynosThermal() {
        // Tighten kernel Exynos 5420 TMU hardware trip frequencies as an unkillable kernel failsafe:
        //   trip 0 (75C): 1400 MHz (was 1800 MHz)
        //   trip 1 (90C): 1000 MHz (was 1700 MHz)
        //   trip 2 (110C): 650 MHz (was 1200 MHz)
        if (writeSysfs(kTmuTripFreqPath, "1400 1000 650 650")) {
            ALOGI("Tightened kernel Exynos TMU failsafe trip_freq to 1400/1000/650/650 MHz");
        }

        // Initial synchronous read so getTemperatures() is immediately populated on boot
        pollOnceLocked(false);

        mMonitorThread = std::thread([this] { monitorLoop(); });
    }

    ~ExynosThermal() override {
        mStop.store(true);
        if (mMonitorThread.joinable()) mMonitorThread.join();
    }

    ScopedAStatus getCoolingDevices(std::vector<CoolingDevice>* out_devices) override {
        std::lock_guard<std::mutex> lk(mStateLock);
        *out_devices = buildCoolingDevicesLocked();
        return ScopedAStatus::ok();
    }

    ScopedAStatus getCoolingDevicesWithType(CoolingType in_type,
                                            std::vector<CoolingDevice>* out_devices) override {
        std::lock_guard<std::mutex> lk(mStateLock);
        out_devices->clear();
        for (const auto& c : buildCoolingDevicesLocked()) {
            if (c.type == in_type) out_devices->push_back(c);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getTemperatures(std::vector<Temperature>* out_temperatures) override {
        std::lock_guard<std::mutex> lk(mStateLock);
        pollOnceLocked(false);
        *out_temperatures = mCurTemps;
        return ScopedAStatus::ok();
    }

    ScopedAStatus getTemperaturesWithType(TemperatureType in_type,
                                          std::vector<Temperature>* out_temperatures) override {
        std::lock_guard<std::mutex> lk(mStateLock);
        pollOnceLocked(false);
        out_temperatures->clear();
        for (const auto& t : mCurTemps) {
            if (t.type == in_type) out_temperatures->push_back(t);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getTemperatureThresholds(
            std::vector<TemperatureThreshold>* out_thresholds) override {
        out_thresholds->clear();
        for (const auto& spec : kSensors) {
            out_thresholds->push_back(makeThreshold(spec));
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getTemperatureThresholdsWithType(
            TemperatureType in_type,
            std::vector<TemperatureThreshold>* out_thresholds) override {
        out_thresholds->clear();
        for (const auto& spec : kSensors) {
            if (spec.type == in_type) out_thresholds->push_back(makeThreshold(spec));
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus registerThermalChangedCallback(
            const std::shared_ptr<IThermalChangedCallback>& in_callback) override {
        return registerThermalCbImpl(in_callback, false, TemperatureType::UNKNOWN);
    }

    ScopedAStatus registerThermalChangedCallbackWithType(
            const std::shared_ptr<IThermalChangedCallback>& in_callback,
            TemperatureType in_type) override {
        return registerThermalCbImpl(in_callback, true, in_type);
    }

    ScopedAStatus unregisterThermalChangedCallback(
            const std::shared_ptr<IThermalChangedCallback>& in_callback) override {
        if (!in_callback) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Null callback");
        }
        std::lock_guard<std::mutex> lk(mCbLock);
        auto it = std::remove_if(mThermalCbs.begin(), mThermalCbs.end(),
                                 [&](const ThermalCbEntry& e) {
                                     return interfacesEqual(e.cb, in_callback);
                                 });
        if (it == mThermalCbs.end()) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Callback not registered");
        }
        mThermalCbs.erase(it, mThermalCbs.end());
        return ScopedAStatus::ok();
    }

    ScopedAStatus registerCoolingDeviceChangedCallbackWithType(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback,
            CoolingType in_type) override {
        if (!in_callback) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Null callback");
        }
        std::vector<CoolingDevice> snapshot;
        {
            std::lock_guard<std::mutex> lk(mCbLock);
            for (const auto& e : mCdevCbs) {
                if (interfacesEqual(e.cb, in_callback)) {
                    return ScopedAStatus::fromExceptionCodeWithMessage(
                        EX_ILLEGAL_ARGUMENT, "Callback already registered");
                }
            }
            mCdevCbs.push_back({in_callback, in_type});
        }
        {
            std::lock_guard<std::mutex> lk(mStateLock);
            snapshot = buildCoolingDevicesLocked();
        }
        for (const auto& c : snapshot) {
            if (c.type == in_type) in_callback->notifyCoolingDeviceChanged(c);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus unregisterCoolingDeviceChangedCallback(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback) override {
        if (!in_callback) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Null callback");
        }
        std::lock_guard<std::mutex> lk(mCbLock);
        auto it = std::remove_if(mCdevCbs.begin(), mCdevCbs.end(),
                                 [&](const CdevCbEntry& e) {
                                     return interfacesEqual(e.cb, in_callback);
                                 });
        if (it == mCdevCbs.end()) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Callback not registered");
        }
        mCdevCbs.erase(it, mCdevCbs.end());
        return ScopedAStatus::ok();
    }

    ScopedAStatus forecastSkinTemperature(int32_t /*forecastSeconds*/, float* /*out*/) override {
        return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

  private:
    static TemperatureThreshold makeThreshold(const SensorSpec& spec) {
        TemperatureThreshold t;
        t.type = spec.type;
        t.name = spec.name;
        t.hotThrottlingThresholds.assign(spec.hotThresholds.begin(), spec.hotThresholds.end());
        t.coldThrottlingThresholds.assign(kNumSeverities, kNan);
        return t;
    }

    ScopedAStatus registerThermalCbImpl(const std::shared_ptr<IThermalChangedCallback>& cb,
                                        bool hasFilter, TemperatureType filterType) {
        if (!cb) {
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                               "Null callback");
        }
        std::vector<Temperature> snapshot;
        {
            std::lock_guard<std::mutex> lk(mCbLock);
            for (const auto& e : mThermalCbs) {
                if (interfacesEqual(e.cb, cb)) {
                    return ScopedAStatus::fromExceptionCodeWithMessage(
                        EX_ILLEGAL_ARGUMENT, "Callback already registered");
                }
            }
            mThermalCbs.push_back({cb, hasFilter, filterType});
        }
        {
            std::lock_guard<std::mutex> lk(mStateLock);
            snapshot = mCurTemps;
        }
        // Immediately report current status to newly registered listener (AOSP contract)
        for (const auto& t : snapshot) {
            if (!hasFilter || t.type == filterType) {
                cb->notifyThrottling(t);
            }
        }
        return ScopedAStatus::ok();
    }

    std::vector<CoolingDevice> buildCoolingDevicesLocked() const {
        return {
            CoolingDevice{.type = CoolingType::CPU,     .name = "exynos-cpu-freq",
                          .value = mCpuCoolingLevel},
            CoolingDevice{.type = CoolingType::GPU,     .name = "mali-gpu-freq",
                          .value = mGpuCoolingLevel},
            CoolingDevice{.type = CoolingType::BATTERY, .name = "sec-battery-siop",
                          .value = mBattCoolingLevel},
        };
    }

    struct PollResult {
        std::vector<Temperature> changedTemps;
        bool cdevChanged = false;
        std::vector<CoolingDevice> cdevs;
        bool screenOff = false;
    };

    PollResult pollOnceLocked(bool applyMitigation) {
        PollResult res;
        float cpuC  = readCpuTempC();
        float gpuC  = readGpuTempC(cpuC);
        float skinC = readTenthC(kSkinThermPath);
        float battC = readTenthC(kBattTempPath);

        const std::array<float, 4> vals = {cpuC, gpuC, skinC, battC};

        if (mCurTemps.size() != kSensors.size()) {
            mCurTemps.resize(kSensors.size());
            for (size_t i = 0; i < kSensors.size(); ++i) {
                mCurTemps[i].type = kSensors[i].type;
                mCurTemps[i].name = kSensors[i].name;
                mCurTemps[i].throttlingStatus = ThrottlingSeverity::NONE;
            }
        }

        int maxSevIdx = 0;
        for (size_t i = 0; i < kSensors.size(); ++i) {
            ThrottlingSeverity prev = mCurTemps[i].throttlingStatus;
            ThrottlingSeverity raw = computeSeverity(vals[i], prev, kSensors[i].hotThresholds);
            ThrottlingSeverity next = raw;

            // Short-burst tolerance for CPU/GPU silicon spikes:
            // Allow brief bursts (up to 6s / 3 samples for LIGHT, 4s / 2 samples for MODERATE)
            // so app launches & page loads run at full speed without premature throttling.
            // SEVERE (>=86C CPU) and above, as well as SKIN/BATTERY, trigger immediately!
            int rawIdx = static_cast<int>(raw);
            int prevIdx = static_cast<int>(prev);
            bool isSilicon = (kSensors[i].type == TemperatureType::CPU ||
                              kSensors[i].type == TemperatureType::GPU);
            if (isSilicon && rawIdx > prevIdx && rawIdx <= static_cast<int>(ThrottlingSeverity::MODERATE)) {
                mBurstCount[i]++;
                int neededSamples = (rawIdx == static_cast<int>(ThrottlingSeverity::LIGHT)) ? 3 : 2;
                if (mBurstCount[i] < neededSamples) {
                    next = prev;  // tolerate short thermal spike
                } else {
                    mBurstCount[i] = 0;
                }
            } else {
                mBurstCount[i] = 0;
            }

            mCurTemps[i].value = vals[i];
            mCurTemps[i].throttlingStatus = next;
            if (static_cast<int>(next) > maxSevIdx) maxSevIdx = static_cast<int>(next);
            if (next != prev) {
                res.changedTemps.push_back(mCurTemps[i]);
                ALOGI("Thermal change %s: %.1f C (severity %d -> %d)",
                      kSensors[i].name, vals[i], static_cast<int>(prev), static_cast<int>(next));
            }
        }

        bool screenOff = isScreenOff();
        bool charging = isCharging();
        int battSoc = readBattCapacity();
        int battMv = readBattVoltageMv();
        res.screenOff = screenOff;

        if (applyMitigation) {
            MitigationProfile target = kMitigation[maxSevIdx];

            // Low-battery / low-voltage sag guard (prevents eDP panel brownout flashes on
            // aged cells during A15+Mali app-switch spikes when VBAT sags near ~3.35-3.45 V):
            //   Level 2 (critical): SOC <= 8% or Vnow < 3450 mV -> A7-only 650 MHz, Mali 266 MHz
            //   Level 1 (caution):  SOC <= 15% or Vnow < 3550 mV -> 1300 MHz A15, Mali 350 MHz
            // Hysteresis prevents oscillation as voltage rebounds under reduced load.
            int prevVoltGuard = mVoltGuardLevel;
            if (!charging) {
                bool crit = (battSoc >= 0 && battSoc <= 8) || (battMv > 0 && battMv < 3450);
                bool low  = (battSoc >= 0 && battSoc <= 15) || (battMv > 0 && battMv < 3550);
                if (crit) {
                    mVoltGuardLevel = 2;
                } else if (mVoltGuardLevel == 2) {
                    bool recoverCrit = (battSoc < 0 || battSoc >= 11) && (battMv < 0 || battMv >= 3550);
                    if (recoverCrit) mVoltGuardLevel = low ? 1 : 0;
                } else if (low) {
                    mVoltGuardLevel = 1;
                } else if (mVoltGuardLevel == 1) {
                    bool recoverLow = (battSoc < 0 || battSoc >= 18) && (battMv < 0 || battMv >= 3650);
                    if (recoverLow) mVoltGuardLevel = 0;
                }
            } else {
                // Even while plugged in, guard deeply drained cells until VBAT recovers >= 3500 mV
                if (battMv > 0 && battMv < 3400) {
                    mVoltGuardLevel = 1;
                } else if (battMv < 0 || battMv >= 3500) {
                    mVoltGuardLevel = 0;
                }
            }
            if (mVoltGuardLevel != prevVoltGuard) {
                ALOGI("Low-voltage guard level %d -> %d (soc=%d%% v=%dmV chg=%d)",
                      prevVoltGuard, mVoltGuardLevel, battSoc, battMv, charging);
            }
            if (mVoltGuardLevel >= 2) {
                if (target.cpuMaxKhz > 650000) target.cpuMaxKhz = 650000;
                if (target.gpuMaxMhz == 0 || target.gpuMaxMhz > 266) target.gpuMaxMhz = 266;
            } else if (mVoltGuardLevel == 1) {
                if (target.cpuMaxKhz > 1300000) target.cpuMaxKhz = 1300000;
                if (target.gpuMaxMhz == 0 || target.gpuMaxMhz > 350) target.gpuMaxMhz = 350;
            }

            // Screen-off & unattended charging guard:
            // When the screen is OFF & charging, lock to 650 MHz virtual (= 4x Cortex-A7 @ 1.3 GHz,
            // <0.8W!) so unattended overnight bg-dexopt/updates NEVER power up the hot A15 cluster.
            // On battery with screen off, allow up to 1.0 GHz. Full 1.9 GHz resumes immediately on wake!
            if (screenOff) {
                int sleepCpuCap = charging ? 650000 : 1000000;
                if (target.cpuMaxKhz > sleepCpuCap) target.cpuMaxKhz = sleepCpuCap;
                if (target.gpuMaxMhz == 0 || target.gpuMaxMhz > 266) target.gpuMaxMhz = 266;
                // While screen is off & charging, proactively ease charge heat if battery >= 36C
                if (charging && !std::isnan(battC) && battC >= 36.0f && target.siopLevel > 70) {
                    target.siopLevel = 70;
                }
            }

            bool changed = false;
            if (target.cpuMaxKhz != mAppliedCpuKhz) {
                if (writeSysfs(kCpuMaxLimitPath, std::to_string(target.cpuMaxKhz))) {
                    ALOGI("SIOP CPU max -> %d kHz (sev=%d cpu=%.1fC skin=%.1fC batt=%.1fC screenOff=%d chg=%d)",
                          target.cpuMaxKhz, maxSevIdx, cpuC, skinC, battC, screenOff, charging);
                    mAppliedCpuKhz = target.cpuMaxKhz;
                    changed = true;
                }
            }
            if (target.gpuMaxMhz != mAppliedGpuMhz) {
                if (writeSysfs(kGpuMaxLockPath, std::to_string(target.gpuMaxMhz))) {
                    ALOGI("SIOP GPU max -> %d MHz (sev=%d)", target.gpuMaxMhz, maxSevIdx);
                    mAppliedGpuMhz = target.gpuMaxMhz;
                    changed = true;
                }
            }
            if (target.siopLevel != mAppliedSiop) {
                if (writeSysfs(kBattSiopPath, std::to_string(target.siopLevel))) {
                    ALOGI("SIOP battery charge level -> %d%% (sev=%d batt=%.1fC)",
                          target.siopLevel, maxSevIdx, battC);
                    mAppliedSiop = target.siopLevel;
                    changed = true;
                }
            }

            int64_t newCpuLv = maxSevIdx;
            int64_t newGpuLv = maxSevIdx;
            int64_t newBattLv = (100 - target.siopLevel) / 10;
            if (changed || newCpuLv != mCpuCoolingLevel || newGpuLv != mGpuCoolingLevel ||
                newBattLv != mBattCoolingLevel) {
                mCpuCoolingLevel = newCpuLv;
                mGpuCoolingLevel = newGpuLv;
                mBattCoolingLevel = newBattLv;
                res.cdevChanged = true;
                res.cdevs = buildCoolingDevicesLocked();
            }
        }
        return res;
    }

    void monitorLoop() {
        ALOGI("Exynos5420 thermal & SIOP monitor loop started (CLOCK_MONOTONIC, 0 wakelocks)");
        while (!mStop.load()) {
            PollResult res;
            {
                std::lock_guard<std::mutex> lk(mStateLock);
                res = pollOnceLocked(true);
            }

            if (!res.changedTemps.empty()) {
                std::vector<ThermalCbEntry> cbs;
                {
                    std::lock_guard<std::mutex> lk(mCbLock);
                    cbs = mThermalCbs;
                }
                for (const auto& t : res.changedTemps) {
                    for (const auto& e : cbs) {
                        if (!e.hasFilter || e.filterType == t.type) {
                            e.cb->notifyThrottling(t);
                        }
                    }
                }
            }

            if (res.cdevChanged) {
                std::vector<CdevCbEntry> cbs;
                {
                    std::lock_guard<std::mutex> lk(mCbLock);
                    cbs = mCdevCbs;
                }
                for (const auto& c : res.cdevs) {
                    for (const auto& e : cbs) {
                        if (e.filterType == c.type) {
                            e.cb->notifyCoolingDeviceChanged(c);
                        }
                    }
                }
            }

            // 2s polling while CPU is awake (0 wakeups in deep sleep because CLOCK_MONOTONIC pauses!)
            monotonicSleepMs(2000);
        }
    }

    std::mutex mStateLock;
    std::vector<Temperature> mCurTemps;
    std::array<int, 4> mBurstCount{{0, 0, 0, 0}};
    int mAppliedCpuKhz = -1;
    int mAppliedGpuMhz = -999;
    int mAppliedSiop   = -1;
    int64_t mCpuCoolingLevel  = 0;
    int64_t mGpuCoolingLevel  = 0;
    int64_t mBattCoolingLevel = 0;
    int mVoltGuardLevel = 0;

    std::mutex mCbLock;
    std::vector<ThermalCbEntry> mThermalCbs;
    std::vector<CdevCbEntry> mCdevCbs;

    std::atomic<bool> mStop{false};
    std::thread mMonitorThread;
};

}  // namespace aidl::android::hardware::thermal::impl::exynos5420

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(2);
    auto thermal = ndk::SharedRefBase::make<
        aidl::android::hardware::thermal::impl::exynos5420::ExynosThermal>();

    const std::string instance =
        std::string(aidl::android::hardware::thermal::impl::exynos5420::ExynosThermal::descriptor) +
        "/default";
    binder_status_t status =
        AServiceManager_addService(thermal->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        ALOGE("Failed to register %s: %d", instance.c_str(), status);
        return 1;
    }
    ALOGI("Registered %s successfully", instance.c_str());
    ABinderProcess_joinThreadPool();
    return 0;
}
