/*
 * Copyright (C) 2026 Samsung SM-P600 (n1awifi) Android 17 Port
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "ExynosVibratorHAL"

#include <aidl/android/hardware/vibrator/BnVibrator.h>
#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl {
namespace android {
namespace hardware {
namespace vibrator {

namespace {

constexpr const char* kEnablePath = "/sys/class/timed_output/vibrator/enable";
constexpr const char* kPwmPath = "/sys/class/timed_output/vibrator/pwm_value";
constexpr int32_t kMaxTimeoutMs = 10000;
constexpr int32_t kMinPwm = 25;   // Minimum PWM duty to spin ERM motor crisply
constexpr int32_t kMaxPwm = 100;
constexpr int32_t kDefaultPwm = 80;

bool writeIntNode(const char* path, int32_t value) {
    std::ofstream ofs(path);
    if (!ofs) {
        ALOGE("Failed to open %s", path);
        return false;
    }
    ofs << value << "\n";
    if (!ofs.good()) {
        ALOGE("Failed to write %d to %s", value, path);
        return false;
    }
    return true;
}

int32_t amplitudeToPwm(float amplitude) {
    float clamped = std::clamp(amplitude, 0.01f, 1.0f);
    return static_cast<int32_t>(std::lround(kMinPwm + clamped * (kMaxPwm - kMinPwm)));
}

}  // namespace

class ExynosVibrator : public BnVibrator {
  public:
    ExynosVibrator() {
        writeIntNode(kPwmPath, kDefaultPwm);
        mWorker = std::thread(&ExynosVibrator::workerLoop, this);
        ALOGI("Exynos5420 max77803_haptic AIDL V2 Vibrator HAL initialized (pwm=%d)", kDefaultPwm);
    }

    ~ExynosVibrator() override {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mShutdown = true;
            mGen++;
            mJobActive = false;
        }
        mCv.notify_all();
        if (mWorker.joinable()) mWorker.join();
    }

    ndk::ScopedAStatus getCapabilities(int32_t* _aidl_return) override {
        *_aidl_return = IVibrator::CAP_ON_CALLBACK |
                        IVibrator::CAP_PERFORM_CALLBACK |
                        IVibrator::CAP_AMPLITUDE_CONTROL;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus off() override {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mGen++;
            mJobActive = false;
            mJob = {};
            writeIntNode(kEnablePath, 0);
        }
        mCv.notify_all();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus on(int32_t timeoutMs,
                          const std::shared_ptr<IVibratorCallback>& callback) override {
        if (timeoutMs <= 0) return off();
        int32_t clampedMs = std::min(timeoutMs, kMaxTimeoutMs);
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mGen++;
            writeIntNode(kPwmPath, mCurrentPwm);
            if (!writeIntNode(kEnablePath, clampedMs)) {
                return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
            }
            mJob = Job{
                .gen = mGen,
                .segments = {{clampedMs, mCurrentPwm, false}},
                .callback = callback,
            };
            mJobActive = (callback != nullptr);
        }
        mCv.notify_all();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus perform(Effect effect, EffectStrength strength,
                               const std::shared_ptr<IVibratorCallback>& callback,
                               int32_t* _aidl_return) override {
        float scale = 0.68f;
        switch (strength) {
            case EffectStrength::LIGHT:  scale = 0.35f; break;
            case EffectStrength::MEDIUM: scale = 0.68f; break;
            case EffectStrength::STRONG: scale = 1.00f; break;
            default:
                return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        int32_t pwm = amplitudeToPwm(scale);

        std::vector<Segment> segs;
        int32_t totalMs = 0;
        switch (effect) {
            case Effect::TEXTURE_TICK:
                segs = {{12, pwm, true}};
                totalMs = 12;
                break;
            case Effect::TICK:
                segs = {{18, pwm, true}};
                totalMs = 18;
                break;
            case Effect::POP:
                segs = {{20, pwm, true}};
                totalMs = 20;
                break;
            case Effect::CLICK:
                segs = {{24, pwm, true}};
                totalMs = 24;
                break;
            case Effect::THUD:
                segs = {{32, pwm, true}};
                totalMs = 32;
                break;
            case Effect::HEAVY_CLICK:
                segs = {{38, std::min(kMaxPwm, pwm + 12), true}};
                totalMs = 38;
                break;
            case Effect::DOUBLE_CLICK:
                segs = {
                    {20, pwm, true},
                    {50, 0, false},
                    {26, std::min(kMaxPwm, pwm + 8), true},
                };
                totalMs = 96;
                break;
            default:
                return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }

        *_aidl_return = totalMs;
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mGen++;
            // Kick off first pulse immediately for lowest latency
            writeIntNode(kPwmPath, segs[0].pwm);
            if (!writeIntNode(kEnablePath, segs[0].durationMs)) {
                return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
            }
            segs[0].needsTrigger = false;
            mJob = Job{
                .gen = mGen,
                .segments = std::move(segs),
                .callback = callback,
            };
            mJobActive = (mJob.segments.size() > 1 || callback != nullptr);
        }
        mCv.notify_all();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getSupportedEffects(std::vector<Effect>* _aidl_return) override {
        *_aidl_return = {
            Effect::CLICK,
            Effect::DOUBLE_CLICK,
            Effect::TICK,
            Effect::THUD,
            Effect::POP,
            Effect::HEAVY_CLICK,
            Effect::TEXTURE_TICK,
        };
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setAmplitude(float amplitude) override {
        if (amplitude <= 0.0f || amplitude > 1.0f) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        std::lock_guard<std::mutex> lock(mMutex);
        mCurrentPwm = amplitudeToPwm(amplitude);
        writeIntNode(kPwmPath, mCurrentPwm);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setExternalControl(bool /*enabled*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    ndk::ScopedAStatus getCompositionDelayMax(int32_t* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getCompositionSizeMax(int32_t* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getSupportedPrimitives(std::vector<CompositePrimitive>* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getPrimitiveDuration(CompositePrimitive /*primitive*/, int32_t* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus compose(const std::vector<CompositeEffect>& /*composite*/,
                               const std::shared_ptr<IVibratorCallback>& /*callback*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getSupportedAlwaysOnEffects(std::vector<Effect>* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus alwaysOnEnable(int32_t /*id*/, Effect /*effect*/, EffectStrength /*strength*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus alwaysOnDisable(int32_t /*id*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getResonantFrequency(float* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getQFactor(float* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getFrequencyResolution(float* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getFrequencyMinimum(float* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getBandwidthAmplitudeMap(std::vector<float>* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getPwlePrimitiveDurationMax(int32_t* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getPwleCompositionSizeMax(int32_t* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus getSupportedBraking(std::vector<Braking>* /*_aidl_return*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    ndk::ScopedAStatus composePwle(const std::vector<PrimitivePwle>& /*composite*/,
                                   const std::shared_ptr<IVibratorCallback>& /*callback*/) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

  private:
    struct Segment {
        int32_t durationMs = 0;
        int32_t pwm = 0;
        bool needsTrigger = false;
    };
    struct Job {
        uint64_t gen = 0;
        std::vector<Segment> segments;
        std::shared_ptr<IVibratorCallback> callback;
    };

    void workerLoop() {
        std::unique_lock<std::mutex> lock(mMutex);
        while (!mShutdown) {
            mCv.wait(lock, [this] { return mShutdown || mJobActive; });
            if (mShutdown) break;

            Job job = mJob;
            mJobActive = false;

            bool canceled = false;
            for (const auto& seg : job.segments) {
                if (seg.needsTrigger && seg.pwm > 0 && seg.durationMs > 0) {
                    writeIntNode(kPwmPath, seg.pwm);
                    writeIntNode(kEnablePath, seg.durationMs);
                }
                if (mCv.wait_for(lock, std::chrono::milliseconds(seg.durationMs),
                                 [this, g = job.gen] { return mShutdown || mGen != g; })) {
                    canceled = true;
                    break;
                }
            }

            if (!canceled && job.callback != nullptr) {
                auto cb = job.callback;
                lock.unlock();
                cb->onComplete();
                lock.lock();
            }
        }
    }

    std::mutex mMutex;
    std::condition_variable mCv;
    std::thread mWorker;
    bool mShutdown = false;
    bool mJobActive = false;
    uint64_t mGen = 0;
    int32_t mCurrentPwm = kDefaultPwm;
    Job mJob;
};

}  // namespace vibrator
}  // namespace hardware
}  // namespace android
}  // namespace aidl

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto vib = ndk::SharedRefBase::make<::aidl::android::hardware::vibrator::ExynosVibrator>();
    const std::string instance =
            std::string(::aidl::android::hardware::vibrator::ExynosVibrator::descriptor) + "/default";
    binder_status_t status = AServiceManager_addService(vib->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK);
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
