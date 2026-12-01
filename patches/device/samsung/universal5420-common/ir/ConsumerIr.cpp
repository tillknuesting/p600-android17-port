/*
 * Android 17 AIDL V1 ConsumerIR HAL for Samsung SM-P600 (Exynos 5420 / n1awifi)
 * driving the Lattice ice4 IR FPGA kernel driver (/sys/class/sec/sec_ir/ir_send).
 *
 * Kernel driver contract (drivers/ice4_fpga/ice4_fpga.c):
 *   - Expects comma-separated unsigned integers with NO spaces: "<freqHz>,<us0>,<us1>,..."
 *   - Kernel computes converting_factor = 1000000 / ir_freq and converts microseconds
 *     to FPGA carrier cycles directly (so userspace passes raw microseconds!).
 *   - Kernel blocks synchronously for emission_time and sets ir_send_result = "1"
 *     when GPIO_IRDA_IRQ confirms both checksum OK and emission complete (ack_number == 6).
 */

#define LOG_TAG "ExynosConsumerIrHAL"

#include <aidl/android/hardware/ir/BnConsumerIr.h>
#include <aidl/android/hardware/ir/ConsumerIrFreqRange.h>
#include <android-base/file.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

#include <mutex>
#include <string>
#include <vector>

namespace aidl::android::hardware::ir::impl::exynos5420 {

using ndk::ScopedAStatus;

constexpr const char* kIrSendPath = "/sys/class/sec/sec_ir/ir_send";
constexpr const char* kIrResultPath = "/sys/class/sec/sec_ir/ir_send_result";

// Lattice ice4 FPGA supports carrier frequencies across the full 30-60 kHz consumer IR band
// (covers 30, 33, 36, 36.7, 38, 38.4, 40, 45.5, 56, 56.8 kHz remotes).
constexpr int32_t kMinFreqHz = 20000;
constexpr int32_t kMaxFreqHz = 60000;
// ice4_fpga.c data[MAX_SIZE=2048] uses 5 header bytes + 2 bytes per pulse/space entry -> max 1021 entries
constexpr size_t kMaxPatternEntries = 1000;

class ExynosConsumerIr : public BnConsumerIr {
  public:
    ScopedAStatus getCarrierFreqs(std::vector<ConsumerIrFreqRange>* _aidl_return) override {
        *_aidl_return = {
            {.minHz = kMinFreqHz, .maxHz = kMaxFreqHz},
        };
        return ScopedAStatus::ok();
    }

    ScopedAStatus transmit(int32_t in_carrierFreqHz,
                           const std::vector<int32_t>& in_pattern) override {
        if (in_carrierFreqHz < kMinFreqHz || in_carrierFreqHz > kMaxFreqHz) {
            ALOGE("Unsupported carrier frequency: %d Hz", in_carrierFreqHz);
            return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        if (in_pattern.empty()) {
            return ScopedAStatus::ok();
        }

        // Build strictly comma-separated "<freqHz>,<us0>,<us1>,..." string (no spaces)
        std::string payload;
        payload.reserve(in_pattern.size() * 6 + 16);
        payload += std::to_string(in_carrierFreqHz);

        size_t count = std::min(in_pattern.size(), kMaxPatternEntries);
        for (size_t i = 0; i < count; ++i) {
            int32_t us = in_pattern[i];
            if (us <= 0) us = 1;  // ice4_fpga.c breaks on _data == 0
            payload.push_back(',');
            payload += std::to_string(us);
        }

        std::lock_guard<std::mutex> lk(mTxLock);
        if (!::android::base::WriteStringToFile(payload, kIrSendPath)) {
            ALOGE("Failed writing IR pattern (%zu entries, %d Hz) to %s: %s",
                  count, in_carrierFreqHz, kIrSendPath, strerror(errno));
            return ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
        }

        std::string ack;
        if (::android::base::ReadFileToString(kIrResultPath, &ack)) {
            ack = ::android::base::Trim(ack);
        }
        ALOGI("IR transmit: freq=%d Hz, entries=%zu, hw_ack=%s",
              in_carrierFreqHz, count, ack.c_str());
        return ScopedAStatus::ok();
    }

  private:
    std::mutex mTxLock;
};

}  // namespace aidl::android::hardware::ir::impl::exynos5420

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto ir = ndk::SharedRefBase::make<
        aidl::android::hardware::ir::impl::exynos5420::ExynosConsumerIr>();

    const std::string instance =
        std::string(aidl::android::hardware::ir::impl::exynos5420::ExynosConsumerIr::descriptor) +
        "/default";
    binder_status_t status = AServiceManager_addService(ir->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        ALOGE("Failed to register %s: %d", instance.c_str(), status);
        return 1;
    }
    ALOGI("Registered %s successfully", instance.c_str());
    ABinderProcess_joinThreadPool();
    return 0;
}
