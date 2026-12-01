/*
 * Android 17 AIDL V1 Camera HAL3 (LEGACY-level) adapter wrapping Exynos 5420
 * HAL1 (camera.universal5420.so / libexynoscamera.so) for Samsung SM-P600
 * (n1awifi): Rear 8 MP SONY IMX134 (id 0) + Front 2 MP SLSI S5K6B2 (id 1).
 */

#define LOG_TAG "ExynosAidlCameraProvider"

#include "../ExynosIonMem.h"

#include <CameraMetadata.h>
#include <aidl/android/hardware/camera/common/CameraDeviceStatus.h>
#include <aidl/android/hardware/camera/common/CameraResourceCost.h>
#include <aidl/android/hardware/camera/common/Status.h>
#include <aidl/android/hardware/camera/common/TorchModeStatus.h>
#include <aidl/android/hardware/camera/common/VendorTagSection.h>
#include <aidl/android/hardware/camera/device/BnCameraDevice.h>
#include <aidl/android/hardware/camera/device/BnCameraDeviceSession.h>
#include <aidl/android/hardware/camera/device/BufferCache.h>
#include <aidl/android/hardware/camera/device/BufferStatus.h>
#include <aidl/android/hardware/camera/device/CameraBlob.h>
#include <aidl/android/hardware/camera/device/CameraBlobId.h>
#include <aidl/android/hardware/camera/device/CameraMetadata.h>
#include <aidl/android/hardware/camera/device/CaptureRequest.h>
#include <aidl/android/hardware/camera/device/CaptureResult.h>
#include <aidl/android/hardware/camera/device/ErrorCode.h>
#include <aidl/android/hardware/camera/device/ErrorMsg.h>
#include <aidl/android/hardware/camera/device/HalStream.h>
#include <aidl/android/hardware/camera/device/ICameraDeviceCallback.h>
#include <aidl/android/hardware/camera/device/NotifyMsg.h>
#include <aidl/android/hardware/camera/device/RequestTemplate.h>
#include <aidl/android/hardware/camera/device/ShutterMsg.h>
#include <aidl/android/hardware/camera/device/Stream.h>
#include <aidl/android/hardware/camera/device/StreamBuffer.h>
#include <aidl/android/hardware/camera/device/StreamConfiguration.h>
#include <aidl/android/hardware/camera/provider/BnCameraProvider.h>
#include <aidl/android/hardware/graphics/common/BufferUsage.h>
#include <aidl/android/hardware/graphics/common/PixelFormat.h>
#include <aidlcommonsupport/NativeHandle.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <camera/CameraParameters.h>
#include <cutils/native_handle.h>
#include <fmq/AidlMessageQueue.h>
#include <hardware/camera.h>
#include <hardware/gralloc.h>
#include <hardware/hardware.h>
#include <libyuv.h>
#include <sync/sync.h>
#include <system/camera_metadata.h>
#include <system/graphics.h>
#include <utils/Log.h>
#include <utils/SystemClock.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using ::aidl::android::hardware::camera::common::CameraDeviceStatus;
using ::aidl::android::hardware::camera::common::CameraResourceCost;
using ::aidl::android::hardware::camera::common::Status;
using ::aidl::android::hardware::camera::common::TorchModeStatus;
using ::aidl::android::hardware::camera::common::VendorTagSection;
using ::aidl::android::hardware::camera::device::BnCameraDevice;
using ::aidl::android::hardware::camera::device::BnCameraDeviceSession;
using ::aidl::android::hardware::camera::device::BufferCache;
using ::aidl::android::hardware::camera::device::BufferStatus;
using ::aidl::android::hardware::camera::device::CameraBlob;
using ::aidl::android::hardware::camera::device::CameraBlobId;
using ::aidl::android::hardware::camera::device::CameraOfflineSessionInfo;
using ::aidl::android::hardware::camera::device::CaptureRequest;
using ::aidl::android::hardware::camera::device::CaptureResult;
using ::aidl::android::hardware::camera::device::ErrorCode;
using ::aidl::android::hardware::camera::device::ErrorMsg;
using ::aidl::android::hardware::camera::device::HalStream;
using ::aidl::android::hardware::camera::device::ICameraDevice;
using ::aidl::android::hardware::camera::device::ICameraDeviceCallback;
using ::aidl::android::hardware::camera::device::ICameraDeviceSession;
using ::aidl::android::hardware::camera::device::ICameraInjectionSession;
using ::aidl::android::hardware::camera::device::ICameraOfflineSession;
using ::aidl::android::hardware::camera::device::NotifyMsg;
using ::aidl::android::hardware::camera::device::RequestTemplate;
using ::aidl::android::hardware::camera::device::ShutterMsg;
using ::aidl::android::hardware::camera::device::Stream;
using ::aidl::android::hardware::camera::device::StreamBuffer;
using ::aidl::android::hardware::camera::device::StreamConfiguration;
using ::aidl::android::hardware::camera::provider::BnCameraProvider;
using ::aidl::android::hardware::camera::provider::CameraIdAndStreamCombination;
using ::aidl::android::hardware::camera::provider::ConcurrentCameraIdCombination;
using ::aidl::android::hardware::camera::provider::ICameraProviderCallback;
using ::aidl::android::hardware::common::NativeHandle;
using ::aidl::android::hardware::common::fmq::MQDescriptor;
using ::aidl::android::hardware::common::fmq::SynchronizedReadWrite;
using ::aidl::android::hardware::graphics::common::BufferUsage;
using ::aidl::android::hardware::graphics::common::PixelFormat;
using AidlCameraMetadata = ::aidl::android::hardware::camera::device::CameraMetadata;
using HelperCameraMetadata = ::android::hardware::camera::common::V1_0::helper::CameraMetadata;
using MetadataQueue = ::android::AidlMessageQueue<int8_t, SynchronizedReadWrite>;

constexpr size_t kFmqSize = 1024 * 1024;  // 1 MB FMQ
constexpr int32_t kMaxJpegSize = 8 * 1024 * 1024;

inline ndk::ScopedAStatus fromStatus(Status s) {
    return (s == Status::OK) ? ndk::ScopedAStatus::ok()
                             : ndk::ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(s));
}

inline void metadataToAidl(const HelperCameraMetadata& md, AidlCameraMetadata* out) {
    const camera_metadata_t* raw = md.getAndLock();
    if (raw) {
        size_t sz = get_camera_metadata_size(raw);
        const uint8_t* ptr = reinterpret_cast<const uint8_t*>(raw);
        out->metadata.assign(ptr, ptr + sz);
        md.unlock(raw);
    } else {
        out->metadata.clear();
    }
}

struct Size2D {
    int32_t w;
    int32_t h;
};

static const std::vector<Size2D> kRearPreviewSizes = {
    {1920, 1080}, {1440, 1080}, {1280, 720}, {960, 720}, {720, 480}, {640, 480}, {320, 240}
};
static const std::vector<Size2D> kRearPictureSizes = {
    {3264, 2448}, {3264, 1836}, {2048, 1536}, {1920, 1080}, {1280, 720}, {640, 480}
};
static const std::vector<Size2D> kFrontPreviewSizes = {
    {1920, 1080}, {1440, 1080}, {1280, 720}, {960, 720}, {640, 480}, {320, 240}
};
static const std::vector<Size2D> kFrontPictureSizes = {
    {1920, 1080}, {1440, 1080}, {1280, 720}, {640, 480}
};

// Build complete, Android 17-compliant LEGACY CameraCharacteristics
static void buildStaticCharacteristics(int camId, HelperCameraMetadata* md) {
    const bool isRear = (camId == 0);
    const auto& prevSizes = isRear ? kRearPreviewSizes : kFrontPreviewSizes;
    const auto& picSizes = isRear ? kRearPictureSizes : kFrontPictureSizes;
    const int32_t activeW = isRear ? 3264 : 1920;
    const int32_t activeH = isRear ? 2448 : 1080;

    auto u8 = [&](uint32_t tag, std::initializer_list<uint8_t> v) {
        std::vector<uint8_t> d(v);
        md->update(tag, d.data(), d.size());
    };
    auto i32 = [&](uint32_t tag, std::initializer_list<int32_t> v) {
        std::vector<int32_t> d(v);
        md->update(tag, d.data(), d.size());
    };
    auto f32 = [&](uint32_t tag, std::initializer_list<float> v) {
        std::vector<float> d(v);
        md->update(tag, d.data(), d.size());
    };

    u8(ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL, {ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_LEGACY});
    u8(ANDROID_LENS_FACING, {static_cast<uint8_t>(isRear ? ANDROID_LENS_FACING_BACK : ANDROID_LENS_FACING_FRONT)});
    i32(ANDROID_SENSOR_ORIENTATION, {0});  // SM-P600 is a natural landscape tablet
    u8(ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE, {ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE_UNKNOWN});
    i32(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, {0, 0, activeW, activeH});
    i32(ANDROID_SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE, {0, 0, activeW, activeH});
    i32(ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, {activeW, activeH});
    f32(ANDROID_SENSOR_INFO_PHYSICAL_SIZE, {isRear ? 4.54f : 2.75f, isRear ? 3.42f : 1.55f});
    int64_t maxFrameDur = 1000000000LL / 15;
    md->update(ANDROID_SENSOR_INFO_MAX_FRAME_DURATION, &maxFrameDur, 1);
    i32(ANDROID_SENSOR_AVAILABLE_TEST_PATTERN_MODES, {ANDROID_SENSOR_TEST_PATTERN_MODE_OFF});
    u8(ANDROID_SENSOR_READOUT_TIMESTAMP, {ANDROID_SENSOR_READOUT_TIMESTAMP_NOT_SUPPORTED});

    // Lens
    f32(ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, {isRear ? 3.70f : 2.20f});
    f32(ANDROID_LENS_INFO_AVAILABLE_APERTURES, {2.4f});
    f32(ANDROID_LENS_INFO_AVAILABLE_FILTER_DENSITIES, {0.0f});
    u8(ANDROID_LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION, {ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF});
    f32(ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE, {isRear ? 10.0f : 0.0f});
    f32(ANDROID_LENS_INFO_HYPERFOCAL_DISTANCE, {isRear ? 0.5f : 0.0f});
    u8(ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION, {ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION_UNCALIBRATED});

    // Flash
    u8(ANDROID_FLASH_INFO_AVAILABLE, {static_cast<uint8_t>(isRear ? ANDROID_FLASH_INFO_AVAILABLE_TRUE : ANDROID_FLASH_INFO_AVAILABLE_FALSE)});

    // Control / 3A
    u8(ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES, {ANDROID_COLOR_CORRECTION_ABERRATION_MODE_OFF});
    u8(ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES, {
        ANDROID_CONTROL_AE_ANTIBANDING_MODE_OFF,
        ANDROID_CONTROL_AE_ANTIBANDING_MODE_50HZ,
        ANDROID_CONTROL_AE_ANTIBANDING_MODE_60HZ,
        ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO,
    });
    if (isRear) {
        u8(ANDROID_CONTROL_AE_AVAILABLE_MODES, {
            ANDROID_CONTROL_AE_MODE_ON,
            ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH,
            ANDROID_CONTROL_AE_MODE_ON_ALWAYS_FLASH,
        });
        u8(ANDROID_CONTROL_AF_AVAILABLE_MODES, {
            ANDROID_CONTROL_AF_MODE_OFF,
            ANDROID_CONTROL_AF_MODE_AUTO,
            ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO,
            ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE,
        });
    } else {
        u8(ANDROID_CONTROL_AE_AVAILABLE_MODES, {ANDROID_CONTROL_AE_MODE_ON});
        u8(ANDROID_CONTROL_AF_AVAILABLE_MODES, {ANDROID_CONTROL_AF_MODE_OFF});
    }
    i32(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, {15, 30, 30, 30});
    i32(ANDROID_CONTROL_AE_COMPENSATION_RANGE, {-4, 4});
    camera_metadata_rational_t compStep{1, 2};
    md->update(ANDROID_CONTROL_AE_COMPENSATION_STEP, &compStep, 1);
    u8(ANDROID_CONTROL_AE_LOCK_AVAILABLE, {ANDROID_CONTROL_AE_LOCK_AVAILABLE_FALSE});
    u8(ANDROID_CONTROL_AWB_AVAILABLE_MODES, {
        ANDROID_CONTROL_AWB_MODE_AUTO,
        ANDROID_CONTROL_AWB_MODE_INCANDESCENT,
        ANDROID_CONTROL_AWB_MODE_FLUORESCENT,
        ANDROID_CONTROL_AWB_MODE_DAYLIGHT,
        ANDROID_CONTROL_AWB_MODE_CLOUDY_DAYLIGHT,
    });
    u8(ANDROID_CONTROL_AWB_LOCK_AVAILABLE, {ANDROID_CONTROL_AWB_LOCK_AVAILABLE_FALSE});
    u8(ANDROID_CONTROL_AVAILABLE_EFFECTS, {ANDROID_CONTROL_EFFECT_MODE_OFF});
    u8(ANDROID_CONTROL_AVAILABLE_MODES, {ANDROID_CONTROL_MODE_OFF, ANDROID_CONTROL_MODE_AUTO});
    u8(ANDROID_CONTROL_AVAILABLE_SCENE_MODES, {ANDROID_CONTROL_SCENE_MODE_DISABLED});
    u8(ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES, {ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF});
    i32(ANDROID_CONTROL_MAX_REGIONS, {0, 0, 0});

    // Noise reduction / shading / stats / sync
    u8(ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES, {ANDROID_NOISE_REDUCTION_MODE_OFF, ANDROID_NOISE_REDUCTION_MODE_FAST});
    u8(ANDROID_SHADING_AVAILABLE_MODES, {ANDROID_SHADING_MODE_OFF});
    u8(ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES, {ANDROID_STATISTICS_FACE_DETECT_MODE_OFF});
    u8(ANDROID_STATISTICS_INFO_AVAILABLE_HOT_PIXEL_MAP_MODES, {ANDROID_STATISTICS_HOT_PIXEL_MAP_MODE_OFF});
    u8(ANDROID_STATISTICS_INFO_AVAILABLE_LENS_SHADING_MAP_MODES, {ANDROID_STATISTICS_LENS_SHADING_MAP_MODE_OFF});
    i32(ANDROID_STATISTICS_INFO_MAX_FACE_COUNT, {0});
    i32(ANDROID_SYNC_MAX_LATENCY, {ANDROID_SYNC_MAX_LATENCY_UNKNOWN});

    // JPEG
    i32(ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES, {0, 0, 320, 240});
    i32(ANDROID_JPEG_MAX_SIZE, {kMaxJpegSize});

    // Request / pipeline
    u8(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, {ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE});
    i32(ANDROID_REQUEST_MAX_NUM_INPUT_STREAMS, {0});
    i32(ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS, {0, 3, 1});
    i32(ANDROID_REQUEST_PARTIAL_RESULT_COUNT, {1});
    u8(ANDROID_REQUEST_PIPELINE_MAX_DEPTH, {4});

    // Scaler & stream configurations
    f32(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, {1.0f});
    u8(ANDROID_SCALER_CROPPING_TYPE, {ANDROID_SCALER_CROPPING_TYPE_CENTER_ONLY});

    std::vector<int32_t> configs;
    std::vector<int64_t> minDurs;
    std::vector<int64_t> stallDurs;
    auto addStream = [&](int32_t fmt, int32_t w, int32_t h, int64_t minDur, int64_t stall) {
        configs.insert(configs.end(), {fmt, w, h, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT});
        minDurs.insert(minDurs.end(), {fmt, w, h, minDur});
        stallDurs.insert(stallDurs.end(), {fmt, w, h, stall});
    };
    for (const auto& s : prevSizes) {
        addStream(HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, s.w, s.h, 33333333LL, 0);
        addStream(HAL_PIXEL_FORMAT_YCbCr_420_888, s.w, s.h, 33333333LL, 0);
        addStream(HAL_PIXEL_FORMAT_YV12, s.w, s.h, 33333333LL, 0);
    }
    for (const auto& s : picSizes) {
        addStream(HAL_PIXEL_FORMAT_BLOB, s.w, s.h, 33333333LL, 500000000LL);
    }
    md->update(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, configs.data(), configs.size());
    md->update(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, minDurs.data(), minDurs.size());
    md->update(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stallDurs.data(), stallDurs.size());

    // Available keys lists
    const std::vector<int32_t> reqKeys = {
        ANDROID_COLOR_CORRECTION_ABERRATION_MODE,
        ANDROID_CONTROL_AE_ANTIBANDING_MODE,
        ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION,
        ANDROID_CONTROL_AE_LOCK,
        ANDROID_CONTROL_AE_MODE,
        ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
        ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
        ANDROID_CONTROL_AF_MODE,
        ANDROID_CONTROL_AF_TRIGGER,
        ANDROID_CONTROL_AWB_LOCK,
        ANDROID_CONTROL_AWB_MODE,
        ANDROID_CONTROL_CAPTURE_INTENT,
        ANDROID_CONTROL_EFFECT_MODE,
        ANDROID_CONTROL_MODE,
        ANDROID_CONTROL_SCENE_MODE,
        ANDROID_CONTROL_VIDEO_STABILIZATION_MODE,
        ANDROID_FLASH_MODE,
        ANDROID_JPEG_ORIENTATION,
        ANDROID_JPEG_QUALITY,
        ANDROID_JPEG_THUMBNAIL_QUALITY,
        ANDROID_JPEG_THUMBNAIL_SIZE,
        ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
        ANDROID_NOISE_REDUCTION_MODE,
        ANDROID_SCALER_CROP_REGION,
        ANDROID_SENSOR_TEST_PATTERN_MODE,
        ANDROID_STATISTICS_FACE_DETECT_MODE,
        ANDROID_STATISTICS_HOT_PIXEL_MAP_MODE,
    };
    md->update(ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, reqKeys.data(), reqKeys.size());

    const std::vector<int32_t> resKeys = {
        ANDROID_COLOR_CORRECTION_ABERRATION_MODE,
        ANDROID_CONTROL_AE_ANTIBANDING_MODE,
        ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION,
        ANDROID_CONTROL_AE_LOCK,
        ANDROID_CONTROL_AE_MODE,
        ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
        ANDROID_CONTROL_AE_STATE,
        ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
        ANDROID_CONTROL_AF_MODE,
        ANDROID_CONTROL_AF_STATE,
        ANDROID_CONTROL_AF_TRIGGER,
        ANDROID_CONTROL_AWB_LOCK,
        ANDROID_CONTROL_AWB_MODE,
        ANDROID_CONTROL_AWB_STATE,
        ANDROID_CONTROL_CAPTURE_INTENT,
        ANDROID_CONTROL_EFFECT_MODE,
        ANDROID_CONTROL_MODE,
        ANDROID_CONTROL_SCENE_MODE,
        ANDROID_CONTROL_VIDEO_STABILIZATION_MODE,
        ANDROID_FLASH_MODE,
        ANDROID_FLASH_STATE,
        ANDROID_JPEG_ORIENTATION,
        ANDROID_JPEG_QUALITY,
        ANDROID_JPEG_THUMBNAIL_QUALITY,
        ANDROID_JPEG_THUMBNAIL_SIZE,
        ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
        ANDROID_NOISE_REDUCTION_MODE,
        ANDROID_REQUEST_PIPELINE_DEPTH,
        ANDROID_SCALER_CROP_REGION,
        ANDROID_SENSOR_TIMESTAMP,
        ANDROID_STATISTICS_FACE_DETECT_MODE,
        ANDROID_STATISTICS_HOT_PIXEL_MAP_MODE,
        ANDROID_STATISTICS_LENS_SHADING_MAP_MODE,
        ANDROID_STATISTICS_SCENE_FLICKER,
    };
    md->update(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, resKeys.data(), resKeys.size());

    const std::vector<int32_t> charKeys = {
        ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES,
        ANDROID_CONTROL_AE_COMPENSATION_RANGE,
        ANDROID_CONTROL_AE_COMPENSATION_STEP,
        ANDROID_CONTROL_AE_LOCK_AVAILABLE,
        ANDROID_CONTROL_AF_AVAILABLE_MODES,
        ANDROID_CONTROL_AVAILABLE_EFFECTS,
        ANDROID_CONTROL_AVAILABLE_MODES,
        ANDROID_CONTROL_AVAILABLE_SCENE_MODES,
        ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES,
        ANDROID_CONTROL_AWB_AVAILABLE_MODES,
        ANDROID_CONTROL_AWB_LOCK_AVAILABLE,
        ANDROID_CONTROL_MAX_REGIONS,
        ANDROID_FLASH_INFO_AVAILABLE,
        ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL,
        ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES,
        ANDROID_JPEG_MAX_SIZE,
        ANDROID_LENS_FACING,
        ANDROID_LENS_INFO_AVAILABLE_APERTURES,
        ANDROID_LENS_INFO_AVAILABLE_FILTER_DENSITIES,
        ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS,
        ANDROID_LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION,
        ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION,
        ANDROID_LENS_INFO_HYPERFOCAL_DISTANCE,
        ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE,
        ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES,
        ANDROID_REQUEST_AVAILABLE_CAPABILITIES,
        ANDROID_REQUEST_MAX_NUM_INPUT_STREAMS,
        ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS,
        ANDROID_REQUEST_PARTIAL_RESULT_COUNT,
        ANDROID_REQUEST_PIPELINE_MAX_DEPTH,
        ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM,
        ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS,
        ANDROID_SCALER_AVAILABLE_STALL_DURATIONS,
        ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS,
        ANDROID_SCALER_CROPPING_TYPE,
        ANDROID_SENSOR_AVAILABLE_TEST_PATTERN_MODES,
        ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE,
        ANDROID_SENSOR_INFO_MAX_FRAME_DURATION,
        ANDROID_SENSOR_INFO_PHYSICAL_SIZE,
        ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE,
        ANDROID_SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE,
        ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE,
        ANDROID_SENSOR_ORIENTATION,
        ANDROID_SENSOR_READOUT_TIMESTAMP,
        ANDROID_SHADING_AVAILABLE_MODES,
        ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES,
        ANDROID_STATISTICS_INFO_AVAILABLE_HOT_PIXEL_MAP_MODES,
        ANDROID_STATISTICS_INFO_AVAILABLE_LENS_SHADING_MAP_MODES,
        ANDROID_STATISTICS_INFO_MAX_FACE_COUNT,
        ANDROID_SYNC_MAX_LATENCY,
    };
    md->update(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, charKeys.data(), charKeys.size());
}

// =========================================================================
// Internal preview_stream_ops window backed by gralloc.exynos5.so
// =========================================================================
struct InternalPreviewWindow {
    preview_stream_ops ops;
    alloc_device_t* alloc = nullptr;
    const gralloc_module_t* grallocMod = nullptr;
    int width = 1280;
    int height = 720;
    int format = HAL_PIXEL_FORMAT_YCrCb_420_SP;
    int usage = GRALLOC_USAGE_SW_WRITE_OFTEN | GRALLOC_USAGE_SW_READ_OFTEN;
    std::mutex lock;
    struct Slot {
        buffer_handle_t handle = nullptr;
        int stride = 0;
        bool dequeued = false;
    };
    std::vector<Slot> slots;
    // Optional fallback frame sink if CAMERA_MSG_PREVIEW_FRAME is absent
    void (*onFrameFallback)(void* ctx, const uint8_t* nv21, int w, int h) = nullptr;
    void* fallbackCtx = nullptr;
    std::atomic<bool> needFallback{false};

    void freeAll() {
        std::lock_guard<std::mutex> g(lock);
        for (auto& s : slots) {
            if (s.handle && alloc) {
                alloc->free(alloc, s.handle);
                s.handle = nullptr;
            }
        }
        slots.clear();
    }
};

static int pw_set_buffer_count(struct preview_stream_ops* w, int count) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    for (auto& s : pw->slots) {
        if (s.handle && pw->alloc) {
            pw->alloc->free(pw->alloc, s.handle);
            s.handle = nullptr;
        }
    }
    pw->slots.clear();
    if (count < 1) count = 4;
    pw->slots.resize(count);
    for (int i = 0; i < count; i++) {
        int err = pw->alloc->alloc(pw->alloc, pw->width, pw->height, pw->format, pw->usage,
                                   &pw->slots[i].handle, &pw->slots[i].stride);
        if (err != 0) {
            ALOGE("pw_set_buffer_count: gralloc alloc[%d] %dx%d fmt=0x%x usage=0x%x failed: %d",
                  i, pw->width, pw->height, pw->format, pw->usage, err);
            return err;
        }
    }
    ALOGI("pw_set_buffer_count: allocated %d buffers %dx%d stride=%d fmt=0x%x",
          count, pw->width, pw->height, pw->slots[0].stride, pw->format);
    return 0;
}

static int pw_set_buffers_geometry(struct preview_stream_ops* w, int width, int height, int format) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    pw->width = width;
    pw->height = height;
    pw->format = format;
    return 0;
}

static int pw_set_usage(struct preview_stream_ops* w, int usage) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    pw->usage = usage | GRALLOC_USAGE_SW_READ_OFTEN;
    return 0;
}

static int pw_dequeue(struct preview_stream_ops* w, buffer_handle_t** buffer, int* stride) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    for (auto& s : pw->slots) {
        if (!s.dequeued && s.handle) {
            s.dequeued = true;
            *buffer = &s.handle;
            *stride = s.stride;
            return 0;
        }
    }
    return -EBUSY;
}

static int pw_enqueue(struct preview_stream_ops* w, buffer_handle_t* buffer) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    if (pw->needFallback.load() && pw->onFrameFallback && pw->grallocMod && buffer && *buffer) {
        android_ycbcr ycbcr{};
        if (pw->grallocMod->lock_ycbcr &&
            pw->grallocMod->lock_ycbcr(pw->grallocMod, *buffer, GRALLOC_USAGE_SW_READ_OFTEN,
                                       0, 0, pw->width, pw->height, &ycbcr) == 0) {
            if (ycbcr.y && ycbcr.cr && ycbcr.chroma_step == 2) {
                std::vector<uint8_t> tmp(pw->width * pw->height * 3 / 2);
                const uint8_t* sy = reinterpret_cast<const uint8_t*>(ycbcr.y);
                for (int r = 0; r < pw->height; r++) {
                    memcpy(tmp.data() + r * pw->width, sy + r * ycbcr.ystride, pw->width);
                }
                const uint8_t* svu = reinterpret_cast<const uint8_t*>(ycbcr.cr);
                uint8_t* dvu = tmp.data() + pw->width * pw->height;
                for (int r = 0; r < pw->height / 2; r++) {
                    memcpy(dvu + r * pw->width, svu + r * ycbcr.cstride, pw->width);
                }
                pw->onFrameFallback(pw->fallbackCtx, tmp.data(), pw->width, pw->height);
            }
            pw->grallocMod->unlock(pw->grallocMod, *buffer);
        }
    }
    for (auto& s : pw->slots) {
        if (&s.handle == buffer || s.handle == *buffer) {
            s.dequeued = false;
            return 0;
        }
    }
    return 0;
}

static int pw_cancel(struct preview_stream_ops* w, buffer_handle_t* buffer) {
    auto* pw = reinterpret_cast<InternalPreviewWindow*>(w);
    std::lock_guard<std::mutex> g(pw->lock);
    for (auto& s : pw->slots) {
        if (&s.handle == buffer || s.handle == *buffer) {
            s.dequeued = false;
            return 0;
        }
    }
    return 0;
}

static int pw_lock(struct preview_stream_ops*, buffer_handle_t*) { return 0; }
static int pw_set_crop(struct preview_stream_ops*, int, int, int, int) { return 0; }
static int pw_set_swap_interval(struct preview_stream_ops*, int) { return 0; }
static int pw_get_min_undequeued(const struct preview_stream_ops*, int* count) { *count = 2; return 0; }
static int pw_set_timestamp(struct preview_stream_ops*, int64_t) { return 0; }

static std::mutex gCameraHwLock;

// =========================================================================
// AIDL V1 ICameraDeviceSession wrapping HAL1 camera_device_t
// =========================================================================
class ExynosCameraSession : public BnCameraDeviceSession {
  public:
    ExynosCameraSession(int camId, camera_device_t* dev, const gralloc_module_t* gmod,
                        alloc_device_t* galloc, std::shared_ptr<ICameraDeviceCallback> cb)
        : mCamId(camId), mDev(dev), mGrallocMod(gmod), mGrallocAlloc(galloc), mCallback(std::move(cb)) {
        mReqFmq = std::make_unique<MetadataQueue>(kFmqSize, false);
        mResFmq = std::make_unique<MetadataQueue>(kFmqSize, false);

        memset(&mWin.ops, 0, sizeof(mWin.ops));
        mWin.alloc = galloc;
        mWin.grallocMod = gmod;
        mWin.ops.dequeue_buffer = pw_dequeue;
        mWin.ops.enqueue_buffer = pw_enqueue;
        mWin.ops.cancel_buffer = pw_cancel;
        mWin.ops.lock_buffer = pw_lock;
        mWin.ops.set_buffer_count = pw_set_buffer_count;
        mWin.ops.set_buffers_geometry = pw_set_buffers_geometry;
        mWin.ops.set_crop = pw_set_crop;
        mWin.ops.set_usage = pw_set_usage;
        mWin.ops.set_swap_interval = pw_set_swap_interval;
        mWin.ops.get_min_undequeued_buffer_count = pw_get_min_undequeued;
        mWin.ops.set_timestamp = pw_set_timestamp;
        mWin.onFrameFallback = &ExynosCameraSession::onFallbackFrameStatic;
        mWin.fallbackCtx = this;
        mWin.needFallback.store(true);

        initTemplates();

        mDev->ops->set_callbacks(mDev, &ExynosCameraSession::sNotifyCb,
                                 &ExynosCameraSession::sDataCb,
                                 &ExynosCameraSession::sDataTsCb,
                                 &exynos_cam::ion_request_memory, this);
        mDev->ops->enable_msg_type(mDev, CAMERA_MSG_ERROR | CAMERA_MSG_SHUTTER |
                                         CAMERA_MSG_FOCUS | CAMERA_MSG_PREVIEW_FRAME |
                                         CAMERA_MSG_COMPRESSED_IMAGE);
        mDev->ops->set_preview_window(mDev, &mWin.ops);

        mWorker = std::thread(&ExynosCameraSession::workerLoop, this);
    }

    ~ExynosCameraSession() override { closeInternal(); }

    ndk::ScopedAStatus close() override {
        closeInternal();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCaptureRequestMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* _aidl_return) override {
        *_aidl_return = mReqFmq->dupeDesc();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCaptureResultMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* _aidl_return) override {
        *_aidl_return = mResFmq->dupeDesc();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus constructDefaultRequestSettings(
            RequestTemplate in_type, AidlCameraMetadata* _aidl_return) override {
        auto it = mTemplates.find(in_type);
        if (it == mTemplates.end()) {
            return fromStatus(Status::ILLEGAL_ARGUMENT);
        }
        *_aidl_return = it->second;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus configureStreams(
            const StreamConfiguration& in_cfg, std::vector<HalStream>* _aidl_return) override {
        std::lock_guard<std::mutex> lock(mSessionLock);
        if (mClosed) return fromStatus(Status::INTERNAL_ERROR);
        ALOGI("configureStreams(cam=%d): %zu streams", mCamId, in_cfg.streams.size());

        // Stop active preview cleanly before reconfiguring
        stopPreviewLocked();
        clearAllCachedBuffersLocked();
        mStreams.clear();
        mStreamOverrideFmt.clear();

        int32_t targetPrevW = 1280, targetPrevH = 720;
        int32_t targetPicW = (mCamId == 0) ? 3264 : 1920;
        int32_t targetPicH = (mCamId == 0) ? 2448 : 1080;
        bool hasPrev = false;

        _aidl_return->resize(in_cfg.streams.size());
        for (size_t i = 0; i < in_cfg.streams.size(); i++) {
            const auto& s = in_cfg.streams[i];
            mStreams[s.id] = s;
            auto& hs = (*_aidl_return)[i];
            hs.id = s.id;
            hs.overrideDataSpace = s.dataSpace;
            hs.producerUsage = static_cast<BufferUsage>(
                static_cast<int64_t>(s.usage) |
                static_cast<int64_t>(BufferUsage::CPU_WRITE_OFTEN) |
                static_cast<int64_t>(BufferUsage::CAMERA_OUTPUT));
            hs.consumerUsage = static_cast<BufferUsage>(0);
            hs.maxBuffers = (s.format == PixelFormat::BLOB) ? 1 : 4;

            bool isVideoEnc = (static_cast<int64_t>(s.usage) &
                               static_cast<int64_t>(BufferUsage::VIDEO_ENCODER)) != 0;
            if (s.format == PixelFormat::IMPLEMENTATION_DEFINED) {
                hs.overrideFormat = isVideoEnc ? PixelFormat::YCBCR_420_888 : PixelFormat::RGBA_8888;
            } else {
                hs.overrideFormat = s.format;
            }
            mStreamOverrideFmt[s.id] = hs.overrideFormat;

            ALOGI("  stream id=%d %dx%d fmt=%d -> overrideFmt=%d maxBuf=%d",
                  s.id, s.width, s.height, (int)s.format, (int)hs.overrideFormat, hs.maxBuffers);

            if (s.format == PixelFormat::BLOB) {
                targetPicW = s.width;
                targetPicH = s.height;
            } else if (!hasPrev || (s.width * s.height > targetPrevW * targetPrevH)) {
                targetPrevW = s.width;
                targetPrevH = s.height;
                hasPrev = true;
            }
        }

        // Pick closest supported ExynosCamera preview resolution
        const auto& suppPrev = (mCamId == 0) ? kRearPreviewSizes : kFrontPreviewSizes;
        Size2D bestPrev = suppPrev[0];
        int bestDiff = 1 << 30;
        for (const auto& cand : suppPrev) {
            int diff = abs(cand.w - targetPrevW) + abs(cand.h - targetPrevH);
            if (diff < bestDiff) {
                bestDiff = diff;
                bestPrev = cand;
            }
        }
        mPreviewW = bestPrev.w;
        mPreviewH = bestPrev.h;
        mPictureW = targetPicW;
        mPictureH = targetPicH;

        applyHal1ParametersLocked();
        startPreviewLocked();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus processCaptureRequest(
            const std::vector<CaptureRequest>& in_requests,
            const std::vector<BufferCache>& in_cachesToRemove,
            int32_t* _aidl_return) override {
        *_aidl_return = 0;
        if (mClosed) return fromStatus(Status::INTERNAL_ERROR);

        {
            std::lock_guard<std::mutex> lock(mBufCacheLock);
            for (const auto& c : in_cachesToRemove) {
                removeCachedBufferLocked(c.streamId, c.bufferId);
            }
        }

        int32_t submitted = 0;
        for (const auto& req : in_requests) {
            QueuedReq qr;
            qr.frameNumber = req.frameNumber;

            // Read settings (FMQ or inline)
            std::vector<uint8_t> rawSettings;
            if (req.fmqSettingsSize > 0) {
                rawSettings.resize(req.fmqSettingsSize);
                if (!mReqFmq->read(reinterpret_cast<int8_t*>(rawSettings.data()), req.fmqSettingsSize)) {
                    ALOGE("Failed reading request settings from FMQ");
                    rawSettings.clear();
                }
            } else if (!req.settings.metadata.empty()) {
                rawSettings = req.settings.metadata;
            }

            if (!rawSettings.empty()) {
                mLastSettings = rawSettings;
            }
            qr.settings = mLastSettings;

            // Import/cache output buffer handles
            for (const auto& sb : req.outputBuffers) {
                native_handle_t* h = importOrLookupBuffer(sb);
                int acquireFence = -1;
                if (!sb.acquireFence.fds.empty()) {
                    acquireFence = dup(sb.acquireFence.fds[0].get());
                }
                qr.buffers.push_back({sb.streamId, sb.bufferId, h, acquireFence});
            }

            {
                std::lock_guard<std::mutex> lk(mReqLock);
                mReqQueue.push_back(std::move(qr));
            }
            mReqCv.notify_one();
            submitted++;
        }

        *_aidl_return = submitted;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus flush() override {
        ALOGI("flush(cam=%d)", mCamId);
        mFlushing.store(true);
        mFrameCv.notify_all();
        mJpegCv.notify_all();
        mReqCv.notify_all();
        // Wait briefly for worker to drain queued requests
        for (int i = 0; i < 50; i++) {
            {
                std::lock_guard<std::mutex> lk(mReqLock);
                if (mReqQueue.empty() && !mWorkerBusy.load()) break;
            }
            usleep(10000);
        }
        mFlushing.store(false);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus isReconfigurationRequired(
            const AidlCameraMetadata&, const AidlCameraMetadata&, bool* _aidl_return) override {
        *_aidl_return = false;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus signalStreamFlush(const std::vector<int32_t>&, int32_t) override {
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus switchToOffline(
            const std::vector<int32_t>&, CameraOfflineSessionInfo*,
            std::shared_ptr<ICameraOfflineSession>* _aidl_return) override {
        *_aidl_return = nullptr;
        return fromStatus(Status::ILLEGAL_ARGUMENT);
    }

    ndk::ScopedAStatus repeatingRequestEnd(int32_t, const std::vector<int32_t>&) override {
        return ndk::ScopedAStatus::ok();
    }

  private:
    struct PendingBuf {
        int32_t streamId;
        int64_t bufferId;
        native_handle_t* handle;
        int acquireFence;
    };
    struct QueuedReq {
        int32_t frameNumber = 0;
        std::vector<uint8_t> settings;
        std::vector<PendingBuf> buffers;
    };

    void initTemplates() {
        HelperCameraMetadata base;
        auto u8 = [&](uint32_t tag, uint8_t v) { base.update(tag, &v, 1); };
        auto i32 = [&](uint32_t tag, std::initializer_list<int32_t> v) {
            std::vector<int32_t> d(v);
            base.update(tag, d.data(), d.size());
        };
        u8(ANDROID_COLOR_CORRECTION_ABERRATION_MODE, ANDROID_COLOR_CORRECTION_ABERRATION_MODE_OFF);
        i32(ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, {0});
        u8(ANDROID_CONTROL_AE_LOCK, ANDROID_CONTROL_AE_LOCK_OFF);
        u8(ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
        u8(ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
        i32(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, {15, 30});
        u8(ANDROID_CONTROL_AE_ANTIBANDING_MODE, ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO);
        u8(ANDROID_CONTROL_AF_MODE, mCamId == 0 ? ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE : ANDROID_CONTROL_AF_MODE_OFF);
        u8(ANDROID_CONTROL_AF_TRIGGER, ANDROID_CONTROL_AF_TRIGGER_IDLE);
        u8(ANDROID_CONTROL_AWB_LOCK, ANDROID_CONTROL_AWB_LOCK_OFF);
        u8(ANDROID_CONTROL_AWB_MODE, ANDROID_CONTROL_AWB_MODE_AUTO);
        u8(ANDROID_CONTROL_EFFECT_MODE, ANDROID_CONTROL_EFFECT_MODE_OFF);
        u8(ANDROID_CONTROL_MODE, ANDROID_CONTROL_MODE_AUTO);
        u8(ANDROID_CONTROL_SCENE_MODE, ANDROID_CONTROL_SCENE_MODE_DISABLED);
        u8(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF);
        u8(ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
        i32(ANDROID_JPEG_ORIENTATION, {0});
        u8(ANDROID_JPEG_QUALITY, 90);
        u8(ANDROID_JPEG_THUMBNAIL_QUALITY, 85);
        i32(ANDROID_JPEG_THUMBNAIL_SIZE, {320, 240});
        u8(ANDROID_LENS_OPTICAL_STABILIZATION_MODE, ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF);
        u8(ANDROID_NOISE_REDUCTION_MODE, ANDROID_NOISE_REDUCTION_MODE_FAST);
        i32(ANDROID_SCALER_CROP_REGION, {0, 0, mCamId == 0 ? 3264 : 1920, mCamId == 0 ? 2448 : 1080});
        i32(ANDROID_SENSOR_TEST_PATTERN_MODE, {ANDROID_SENSOR_TEST_PATTERN_MODE_OFF});
        u8(ANDROID_STATISTICS_FACE_DETECT_MODE, ANDROID_STATISTICS_FACE_DETECT_MODE_OFF);
        u8(ANDROID_STATISTICS_HOT_PIXEL_MAP_MODE, ANDROID_STATISTICS_HOT_PIXEL_MAP_MODE_OFF);

        const std::pair<RequestTemplate, uint8_t> list[] = {
            {RequestTemplate::PREVIEW, ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW},
            {RequestTemplate::STILL_CAPTURE, ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE},
            {RequestTemplate::VIDEO_RECORD, ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_RECORD},
            {RequestTemplate::VIDEO_SNAPSHOT, ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_SNAPSHOT},
        };
        for (const auto& [tmpl, intent] : list) {
            HelperCameraMetadata copy = base;
            copy.update(ANDROID_CONTROL_CAPTURE_INTENT, &intent, 1);
            if (tmpl == RequestTemplate::VIDEO_RECORD && mCamId == 0) {
                uint8_t af = ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO;
                copy.update(ANDROID_CONTROL_AF_MODE, &af, 1);
            }
            AidlCameraMetadata aidlMd;
            metadataToAidl(copy, &aidlMd);
            mTemplates[tmpl] = std::move(aidlMd);
        }
    }

    void applyHal1ParametersLocked() {
        if (!mDev) return;
        char* raw = mDev->ops->get_parameters(mDev);
        if (!raw) return;
        ::android::CameraParameters p;
        p.unflatten(::android::String8(raw));
        mDev->ops->put_parameters(mDev, raw);

        p.setPreviewSize(mPreviewW, mPreviewH);
        p.setPreviewFormat("yuv420sp");
        p.setPictureSize(mPictureW, mPictureH);
        p.setPictureFormat("jpeg");
        p.set(::android::CameraParameters::KEY_JPEG_QUALITY, mJpegQuality);
        p.set(::android::CameraParameters::KEY_ROTATION, mJpegOrientation);
        if (mCamId == 0) {
            p.set(::android::CameraParameters::KEY_FOCUS_MODE,
                  ::android::CameraParameters::FOCUS_MODE_CONTINUOUS_PICTURE);
            p.set(::android::CameraParameters::KEY_FLASH_MODE, mFlashMode.c_str());
        }
        ::android::String8 flat = p.flatten();
        int rc = mDev->ops->set_parameters(mDev, flat.c_str());
        ALOGI("applyHal1Parameters(cam=%d): prev=%dx%d pic=%dx%d q=%d rot=%d flash=%s -> rc=%d",
              mCamId, mPreviewW, mPreviewH, mPictureW, mPictureH, mJpegQuality,
              mJpegOrientation, mFlashMode.c_str(), rc);
    }

    void startPreviewLocked() {
        if (!mDev || mPreviewRunning) return;
        mDev->ops->enable_msg_type(mDev, CAMERA_MSG_ERROR | CAMERA_MSG_SHUTTER |
                                         CAMERA_MSG_FOCUS | CAMERA_MSG_PREVIEW_FRAME |
                                         CAMERA_MSG_COMPRESSED_IMAGE);
        int rc = mDev->ops->start_preview(mDev);
        ALOGI("startPreview(cam=%d): rc=%d", mCamId, rc);
        if (rc == 0) mPreviewRunning = true;
    }

    void stopPreviewLocked(bool force = false) {
        if (!mDev) return;
        if (force || mPreviewRunning ||
            (mDev->ops->preview_enabled && mDev->ops->preview_enabled(mDev))) {
            mDev->ops->stop_preview(mDev);
        }
        mPreviewRunning = false;
    }

    native_handle_t* importOrLookupBuffer(const StreamBuffer& sb) {
        std::lock_guard<std::mutex> lock(mBufCacheLock);
        auto key = std::make_pair(sb.streamId, sb.bufferId);
        auto it = mBufCache.find(key);
        if (it != mBufCache.end()) {
            return it->second;
        }
        if (sb.buffer.fds.empty() && sb.buffer.ints.empty()) {
            ALOGE("importOrLookupBuffer: missing handle for stream=%d bufId=%lld",
                  sb.streamId, (long long)sb.bufferId);
            return nullptr;
        }
        native_handle_t* h = ::android::makeFromAidl(sb.buffer);
        if (!h) {
            ALOGE("importOrLookupBuffer: makeFromAidl failed");
            return nullptr;
        }
        if (mGrallocMod && mGrallocMod->registerBuffer) {
            int err = mGrallocMod->registerBuffer(mGrallocMod, h);
            if (err != 0) {
                ALOGE("importOrLookupBuffer: registerBuffer failed: %d", err);
                native_handle_close(h);
                native_handle_delete(h);
                return nullptr;
            }
        }
        mBufCache[key] = h;
        return h;
    }

    void removeCachedBufferLocked(int32_t streamId, int64_t bufferId) {
        auto key = std::make_pair(streamId, bufferId);
        auto it = mBufCache.find(key);
        if (it != mBufCache.end()) {
            if (it->second) {
                if (mGrallocMod && mGrallocMod->unregisterBuffer) {
                    mGrallocMod->unregisterBuffer(mGrallocMod, it->second);
                }
                native_handle_close(it->second);
                native_handle_delete(it->second);
            }
            mBufCache.erase(it);
        }
    }

    void clearAllCachedBuffersLocked() {
        std::lock_guard<std::mutex> lock(mBufCacheLock);
        for (auto& [key, h] : mBufCache) {
            if (h) {
                if (mGrallocMod && mGrallocMod->unregisterBuffer) {
                    mGrallocMod->unregisterBuffer(mGrallocMod, h);
                }
                native_handle_close(h);
                native_handle_delete(h);
            }
        }
        mBufCache.clear();
    }

    void closeInternal() {
        if (mClosed.exchange(true)) return;
        ALOGI("closeInternal(cam=%d)", mCamId);
        mFlushing.store(true);
        mReqCv.notify_all();
        mFrameCv.notify_all();
        mJpegCv.notify_all();
        if (mWorker.joinable()) mWorker.join();

        std::lock_guard<std::mutex> hwLock(gCameraHwLock);
        std::lock_guard<std::mutex> lock(mSessionLock);
        if (mDev) {
            if (mDev->ops->cancel_picture) mDev->ops->cancel_picture(mDev);
            stopPreviewLocked(/*force=*/true);
            mDev->ops->disable_msg_type(mDev, CAMERA_MSG_ALL_MSGS);
            mDev->ops->release(mDev);
            mDev->common.close(&mDev->common);
            mDev = nullptr;
        }
        clearAllCachedBuffersLocked();
        mWin.freeAll();
    }

    // HAL1 static callbacks
    static void sNotifyCb(int32_t msg_type, int32_t ext1, int32_t ext2, void* user) {
        auto* self = reinterpret_cast<ExynosCameraSession*>(user);
        if (!self) return;
        if (msg_type == CAMERA_MSG_FOCUS) {
            self->mAfFocused.store(ext1 != 0);
        } else if (msg_type == CAMERA_MSG_ERROR) {
            ALOGE("HAL1 CAMERA_MSG_ERROR ext1=%d ext2=%d", ext1, ext2);
        }
    }

    static void sDataCb(int32_t msg_type, const camera_memory_t* data, unsigned int /*index*/,
                        camera_frame_metadata_t* /*meta*/, void* user) {
        auto* self = reinterpret_cast<ExynosCameraSession*>(user);
        if (!self || !data || !data->data || data->size == 0) return;

        if (msg_type == CAMERA_MSG_PREVIEW_FRAME) {
            self->mWin.needFallback.store(false);
            self->pushPreviewFrame(reinterpret_cast<const uint8_t*>(data->data),
                                   data->size, self->mPreviewW, self->mPreviewH);
        } else if (msg_type == CAMERA_MSG_COMPRESSED_IMAGE) {
            std::lock_guard<std::mutex> lk(self->mJpegLock);
            const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data->data);
            self->mJpegData.assign(ptr, ptr + data->size);
            self->mJpegReady = true;
            self->mJpegCv.notify_all();
        }
    }

    static void sDataTsCb(int64_t, int32_t, const camera_memory_t*, unsigned int, void*) {}

    static void onFallbackFrameStatic(void* ctx, const uint8_t* nv21, int w, int h) {
        auto* self = reinterpret_cast<ExynosCameraSession*>(ctx);
        if (self) self->pushPreviewFrame(nv21, (size_t)w * h * 3 / 2, w, h);
    }

    void pushPreviewFrame(const uint8_t* nv21, size_t len, int w, int h) {
        size_t need = (size_t)w * h * 3 / 2;
        if (len < need) return;
        {
            std::lock_guard<std::mutex> lk(mFrameLock);
            mLatestNv21.assign(nv21, nv21 + need);
            mLatestW = w;
            mLatestH = h;
            mFrameSeq++;
        }
        mFrameCv.notify_all();
    }

    // Compute aspect-preserving center crop inside an NV21 source frame so streams
    // with a different aspect ratio (e.g. 1440x1080 4:3 preview from 1920x1080 16:9 HAL1)
    // are center-cropped rather than squished/stretched.
    static void computeAspectCrop(int srcW, int srcH, int dstW, int dstH,
                                  int* outX, int* outY, int* outW, int* outH) {
        int cropW = srcW;
        int cropH = srcH;
        const int64_t lhs = static_cast<int64_t>(srcW) * dstH;
        const int64_t rhs = static_cast<int64_t>(dstW) * srcH;
        if (lhs > rhs) {
            cropW = static_cast<int>((static_cast<int64_t>(srcH) * dstW) / dstH) & ~1;
            if (cropW < 2) cropW = 2;
            if (cropW > srcW) cropW = srcW;
        } else if (lhs < rhs) {
            cropH = static_cast<int>((static_cast<int64_t>(srcW) * dstH) / dstW) & ~1;
            if (cropH < 2) cropH = 2;
            if (cropH > srcH) cropH = srcH;
        }
        *outX = ((srcW - cropW) / 2) & ~1;
        *outY = ((srcH - cropH) / 2) & ~1;
        *outW = cropW;
        *outH = cropH;
    }

    bool fillYuvBuffer(native_handle_t* handle, int dstW, int dstH,
                       const uint8_t* srcNv21, int srcW, int srcH) {
        if (!handle || !mGrallocMod || !mGrallocMod->lock_ycbcr) return false;
        android_ycbcr ycbcr{};
        int err = mGrallocMod->lock_ycbcr(mGrallocMod, handle, GRALLOC_USAGE_SW_WRITE_OFTEN,
                                          0, 0, dstW, dstH, &ycbcr);
        if (err != 0) {
            ALOGE("fillYuvBuffer: lock_ycbcr(%dx%d) failed: %d", dstW, dstH, err);
            return false;
        }

        int cropX = 0, cropY = 0, cropW = srcW, cropH = srcH;
        computeAspectCrop(srcW, srcH, dstW, dstH, &cropX, &cropY, &cropW, &cropH);
        const uint8_t* srcY = srcNv21 + cropY * srcW + cropX;
        const uint8_t* srcVU = srcNv21 + srcW * srcH + (cropY / 2) * srcW + cropX;

        if (ycbcr.chroma_step == 2 && ycbcr.y && ycbcr.cb && ycbcr.cr) {
            const bool isNv12 = (reinterpret_cast<uintptr_t>(ycbcr.cb) <
                                 reinterpret_cast<uintptr_t>(ycbcr.cr));
            uint8_t* dstUV = reinterpret_cast<uint8_t*>(isNv12 ? ycbcr.cb : ycbcr.cr);
            uint8_t* dstY = reinterpret_cast<uint8_t*>(ycbcr.y);
            if (cropW == dstW && cropH == dstH) {
                if (isNv12) {
                    libyuv::NV21ToNV12(srcY, srcW, srcVU, srcW,
                                       dstY, ycbcr.ystride, dstUV, ycbcr.cstride,
                                       dstW, dstH);
                } else {
                    for (int r = 0; r < dstH; r++) {
                        memcpy(dstY + r * ycbcr.ystride, srcY + r * srcW, dstW);
                    }
                    for (int r = 0; r < dstH / 2; r++) {
                        memcpy(dstUV + r * ycbcr.cstride, srcVU + r * srcW, dstW);
                    }
                }
            } else {
                std::vector<uint8_t> i420Src(cropW * cropH * 3 / 2);
                uint8_t* sY = i420Src.data();
                uint8_t* sU = sY + cropW * cropH;
                uint8_t* sV = sU + (cropW / 2) * (cropH / 2);
                libyuv::NV21ToI420(srcY, srcW, srcVU, srcW,
                                   sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH);

                std::vector<uint8_t> i420Dst(dstW * dstH * 3 / 2);
                uint8_t* dY = i420Dst.data();
                uint8_t* dU = dY + dstW * dstH;
                uint8_t* dV = dU + (dstW / 2) * (dstH / 2);
                libyuv::I420Scale(sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH,
                                  dY, dstW, dU, dstW / 2, dV, dstW / 2, dstW, dstH,
                                  libyuv::kFilterLinear);

                if (isNv12) {
                    libyuv::I420ToNV12(dY, dstW, dU, dstW / 2, dV, dstW / 2,
                                       dstY, ycbcr.ystride, dstUV, ycbcr.cstride,
                                       dstW, dstH);
                } else {
                    libyuv::I420ToNV21(dY, dstW, dU, dstW / 2, dV, dstW / 2,
                                       dstY, ycbcr.ystride, dstUV, ycbcr.cstride,
                                       dstW, dstH);
                }
            }
        } else if (ycbcr.chroma_step == 1 && ycbcr.y && ycbcr.cb && ycbcr.cr) {
            // Destination is planar YV12 / I420
            if (cropW == dstW && cropH == dstH) {
                libyuv::NV21ToI420(srcY, srcW, srcVU, srcW,
                                   reinterpret_cast<uint8_t*>(ycbcr.y), ycbcr.ystride,
                                   reinterpret_cast<uint8_t*>(ycbcr.cb), ycbcr.cstride,
                                   reinterpret_cast<uint8_t*>(ycbcr.cr), ycbcr.cstride,
                                   dstW, dstH);
            } else {
                std::vector<uint8_t> i420Src(cropW * cropH * 3 / 2);
                uint8_t* sY = i420Src.data();
                uint8_t* sU = sY + cropW * cropH;
                uint8_t* sV = sU + (cropW / 2) * (cropH / 2);
                libyuv::NV21ToI420(srcY, srcW, srcVU, srcW,
                                   sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH);
                libyuv::I420Scale(sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH,
                                  reinterpret_cast<uint8_t*>(ycbcr.y), ycbcr.ystride,
                                  reinterpret_cast<uint8_t*>(ycbcr.cb), ycbcr.cstride,
                                  reinterpret_cast<uint8_t*>(ycbcr.cr), ycbcr.cstride,
                                  dstW, dstH, libyuv::kFilterLinear);
            }
        }

        mGrallocMod->unlock(mGrallocMod, handle);
        return true;
    }

    bool fillRgbaBuffer(native_handle_t* handle, int dstW, int dstH,
                        const uint8_t* srcNv21, int srcW, int srcH) {
        if (!handle || !mGrallocMod || !mGrallocMod->lock) return false;
        void* vaddr = nullptr;
        int err = mGrallocMod->lock(mGrallocMod, handle, GRALLOC_USAGE_SW_WRITE_OFTEN,
                                    0, 0, dstW, dstH, &vaddr);
        if (err != 0 || !vaddr) {
            ALOGE("fillRgbaBuffer: gralloc lock(%dx%d) failed: %d", dstW, dstH, err);
            return false;
        }
        int cropX = 0, cropY = 0, cropW = srcW, cropH = srcH;
        computeAspectCrop(srcW, srcH, dstW, dstH, &cropX, &cropY, &cropW, &cropH);
        const uint8_t* srcY = srcNv21 + cropY * srcW + cropX;
        const uint8_t* srcVU = srcNv21 + srcW * srcH + (cropY / 2) * srcW + cropX;
        // gralloc.exynos5 gralloc_alloc_rgb aligns RGBA_8888 pixel stride to 16
        const int dstStrideBytes = ((dstW + 15) & ~15) * 4;
        uint8_t* dst = reinterpret_cast<uint8_t*>(vaddr);

        if (cropW == dstW && cropH == dstH) {
            // Fast 1:1 center-cropped conversion (e.g. 1920x1080 -> 1440x1080): zero scaling!
            // libyuv ABGR little-endian == [R, G, B, A] in memory == HAL_PIXEL_FORMAT_RGBA_8888
            libyuv::NV21ToABGR(srcY, srcW, srcVU, srcW, dst, dstStrideBytes, dstW, dstH);
        } else {
            std::vector<uint8_t> i420Src(cropW * cropH * 3 / 2);
            uint8_t* sY = i420Src.data();
            uint8_t* sU = sY + cropW * cropH;
            uint8_t* sV = sU + (cropW / 2) * (cropH / 2);
            libyuv::NV21ToI420(srcY, srcW, srcVU, srcW,
                               sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH);

            std::vector<uint8_t> i420Dst(dstW * dstH * 3 / 2);
            uint8_t* dY = i420Dst.data();
            uint8_t* dU = dY + dstW * dstH;
            uint8_t* dV = dU + (dstW / 2) * (dstH / 2);
            libyuv::I420Scale(sY, cropW, sU, cropW / 2, sV, cropW / 2, cropW, cropH,
                              dY, dstW, dU, dstW / 2, dV, dstW / 2, dstW, dstH,
                              libyuv::kFilterLinear);
            libyuv::I420ToABGR(dY, dstW, dU, dstW / 2, dV, dstW / 2,
                               dst, dstStrideBytes, dstW, dstH);
        }
        mGrallocMod->unlock(mGrallocMod, handle);
        return true;
    }

    bool fillBlobBuffer(native_handle_t* handle, int32_t blobBufSize,
                        const std::vector<uint8_t>& jpeg) {
        if (!handle || !mGrallocMod || !mGrallocMod->lock || jpeg.empty()) return false;
        if (blobBufSize <= (int32_t)sizeof(CameraBlob)) blobBufSize = kMaxJpegSize;

        void* vaddr = nullptr;
        int err = mGrallocMod->lock(mGrallocMod, handle, GRALLOC_USAGE_SW_WRITE_OFTEN,
                                    0, 0, blobBufSize, 1, &vaddr);
        if (err != 0 || !vaddr) {
            ALOGE("fillBlobBuffer: gralloc lock(%d) failed: %d", blobBufSize, err);
            return false;
        }
        size_t maxCopy = static_cast<size_t>(blobBufSize) - sizeof(CameraBlob);
        size_t copySz = std::min(jpeg.size(), maxCopy);
        memcpy(vaddr, jpeg.data(), copySz);

        CameraBlob blob{CameraBlobId::JPEG, static_cast<int32_t>(copySz)};
        memcpy(reinterpret_cast<uint8_t*>(vaddr) + blobBufSize - sizeof(CameraBlob),
               &blob, sizeof(CameraBlob));

        mGrallocMod->unlock(mGrallocMod, handle);
        return true;
    }

    void workerLoop() {
        uint64_t lastConsumedSeq = 0;
        while (!mClosed.load()) {
            QueuedReq req;
            {
                std::unique_lock<std::mutex> lk(mReqLock);
                mReqCv.wait(lk, [&] { return mClosed.load() || !mReqQueue.empty(); });
                if (mClosed.load()) break;
                req = std::move(mReqQueue.front());
                mReqQueue.pop_front();
                mWorkerBusy.store(true);
            }

            processOneRequest(req, lastConsumedSeq);
            mWorkerBusy.store(false);
        }
    }

    void processOneRequest(QueuedReq& req, uint64_t& lastConsumedSeq) {
        // Wait & close acquire fences
        for (auto& b : req.buffers) {
            if (b.acquireFence >= 0) {
                if (!mFlushing.load()) sync_wait(b.acquireFence, 1000);
                ::close(b.acquireFence);
                b.acquireFence = -1;
            }
        }

        if (mFlushing.load() || mClosed.load()) {
            sendErrorResult(req);
            return;
        }

        // Inspect request metadata for AF trigger, flash, JPEG quality/orientation
        bool hasBlob = false;
        int32_t blobBufSize = kMaxJpegSize;
        {
            std::lock_guard<std::mutex> sl(mSessionLock);
            for (const auto& b : req.buffers) {
                auto it = mStreams.find(b.streamId);
                if (it != mStreams.end() && it->second.format == PixelFormat::BLOB) {
                    hasBlob = true;
                    if (it->second.bufferSize > 0) blobBufSize = it->second.bufferSize;
                }
            }
        }

        HelperCameraMetadata reqMd;
        if (!req.settings.empty()) {
            const camera_metadata_t* raw =
                reinterpret_cast<const camera_metadata_t*>(req.settings.data());
            size_t mdSize = req.settings.size();
            if (validate_camera_metadata_structure(raw, &mdSize) == 0) {
                reqMd = raw;
            }
        }

        if (mDev) {
            bool paramChanged = false;
            auto jq = reqMd.find(ANDROID_JPEG_QUALITY);
            if (jq.count > 0 && jq.data.u8[0] != mJpegQuality) {
                mJpegQuality = jq.data.u8[0];
                paramChanged = true;
            }
            auto jo = reqMd.find(ANDROID_JPEG_ORIENTATION);
            if (jo.count > 0 && jo.data.i32[0] != mJpegOrientation) {
                mJpegOrientation = jo.data.i32[0];
                paramChanged = true;
            }
            if (mCamId == 0) {
                auto afTrig = reqMd.find(ANDROID_CONTROL_AF_TRIGGER);
                if (afTrig.count > 0) {
                    if (afTrig.data.u8[0] == ANDROID_CONTROL_AF_TRIGGER_START) {
                        mDev->ops->auto_focus(mDev);
                    } else if (afTrig.data.u8[0] == ANDROID_CONTROL_AF_TRIGGER_CANCEL) {
                        mDev->ops->cancel_auto_focus(mDev);
                    }
                }
                auto fm = reqMd.find(ANDROID_FLASH_MODE);
                auto aem = reqMd.find(ANDROID_CONTROL_AE_MODE);
                std::string wantFlash = "off";
                if (fm.count > 0 && fm.data.u8[0] == ANDROID_FLASH_MODE_TORCH) wantFlash = "torch";
                else if (fm.count > 0 && fm.data.u8[0] == ANDROID_FLASH_MODE_SINGLE) wantFlash = "on";
                else if (aem.count > 0 && aem.data.u8[0] == ANDROID_CONTROL_AE_MODE_ON_ALWAYS_FLASH) wantFlash = "on";
                else if (aem.count > 0 && aem.data.u8[0] == ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH) wantFlash = "auto";
                if (wantFlash != mFlashMode) {
                    mFlashMode = wantFlash;
                    paramChanged = true;
                }
            }
            if (paramChanged) {
                std::lock_guard<std::mutex> sl(mSessionLock);
                applyHal1ParametersLocked();
            }
        }

        // Handle JPEG still capture if requested
        std::vector<uint8_t> jpegOut;
        if (hasBlob) {
            {
                std::lock_guard<std::mutex> jl(mJpegLock);
                mJpegReady = false;
                mJpegData.clear();
            }
            {
                std::lock_guard<std::mutex> sl(mSessionLock);
                if (mDev) {
                    int rc = mDev->ops->take_picture(mDev);
                    ALOGI("take_picture(cam=%d, frame=%d): rc=%d", mCamId, req.frameNumber, rc);
                }
            }
            {
                std::unique_lock<std::mutex> jl(mJpegLock);
                mJpegCv.wait_for(jl, std::chrono::milliseconds(5000),
                                 [&] { return mJpegReady || mFlushing.load() || mClosed.load(); });
                if (mJpegReady) jpegOut = std::move(mJpegData);
            }
            // ExynosCameraHWImpl uses ZSL and keeps preview running during take_picture;
            // only restart preview if the HAL actually stopped it.
            {
                std::lock_guard<std::mutex> sl(mSessionLock);
                if (mDev && !mClosed.load()) {
                    bool stillOn = mDev->ops->preview_enabled && mDev->ops->preview_enabled(mDev);
                    if (stillOn) {
                        mPreviewRunning = true;
                    } else {
                        mPreviewRunning = false;
                        startPreviewLocked();
                    }
                }
            }
        }

        // Wait for a fresh live preview NV21 frame if any YUV stream is in this request
        bool needYuv = false;
        {
            std::lock_guard<std::mutex> sl(mSessionLock);
            for (const auto& b : req.buffers) {
                auto it = mStreams.find(b.streamId);
                if (it != mStreams.end() && it->second.format != PixelFormat::BLOB) {
                    needYuv = true;
                    break;
                }
            }
        }

        std::vector<uint8_t> nv21;
        int fw = 0, fh = 0;
        if (needYuv) {
            std::unique_lock<std::mutex> fl(mFrameLock);
            mFrameCv.wait_for(fl, std::chrono::milliseconds(350),
                              [&] { return mFrameSeq > lastConsumedSeq || mFlushing.load() || mClosed.load(); });
            if (!mLatestNv21.empty()) {
                nv21 = mLatestNv21;
                fw = mLatestW;
                fh = mLatestH;
                lastConsumedSeq = mFrameSeq;
            }
        }

        int64_t ts = ::android::elapsedRealtimeNano();

        // Notify shutter
        NotifyMsg nmsg;
        nmsg.set<NotifyMsg::Tag::shutter>(ShutterMsg{
            .frameNumber = req.frameNumber,
            .timestamp = ts,
        });
        mCallback->notify({nmsg});

        // Fill output buffers
        CaptureResult res;
        res.frameNumber = req.frameNumber;
        res.partialResult = 1;
        res.inputBuffer.streamId = -1;
        res.outputBuffers.resize(req.buffers.size());

        for (size_t i = 0; i < req.buffers.size(); i++) {
            const auto& pb = req.buffers[i];
            auto& ob = res.outputBuffers[i];
            ob.streamId = pb.streamId;
            ob.bufferId = pb.bufferId;

            Stream st{};
            PixelFormat ovFmt = PixelFormat::YCBCR_420_888;
            {
                std::lock_guard<std::mutex> sl(mSessionLock);
                auto it = mStreams.find(pb.streamId);
                if (it != mStreams.end()) st = it->second;
                auto oit = mStreamOverrideFmt.find(pb.streamId);
                if (oit != mStreamOverrideFmt.end()) ovFmt = oit->second;
            }

            bool ok = false;
            if (st.format == PixelFormat::BLOB) {
                ok = fillBlobBuffer(pb.handle, blobBufSize, jpegOut);
            } else if (!nv21.empty() && fw > 0 && fh > 0) {
                if (ovFmt == PixelFormat::RGBA_8888) {
                    ok = fillRgbaBuffer(pb.handle, st.width, st.height, nv21.data(), fw, fh);
                } else {
                    ok = fillYuvBuffer(pb.handle, st.width, st.height, nv21.data(), fw, fh);
                }
            }
            ob.status = ok ? BufferStatus::OK : BufferStatus::ERROR;
        }

        // Populate result metadata
        reqMd.update(ANDROID_SENSOR_TIMESTAMP, &ts, 1);
        uint8_t aeState = ANDROID_CONTROL_AE_STATE_CONVERGED;
        uint8_t afState = mCamId == 0 ? ANDROID_CONTROL_AF_STATE_PASSIVE_FOCUSED : ANDROID_CONTROL_AF_STATE_INACTIVE;
        uint8_t awbState = ANDROID_CONTROL_AWB_STATE_CONVERGED;
        uint8_t flashState = mCamId == 0 ? ANDROID_FLASH_STATE_READY : ANDROID_FLASH_STATE_UNAVAILABLE;
        uint8_t pipeDepth = 2;
        uint8_t lsm = ANDROID_STATISTICS_LENS_SHADING_MAP_MODE_OFF;
        uint8_t flicker = ANDROID_STATISTICS_SCENE_FLICKER_NONE;
        reqMd.update(ANDROID_CONTROL_AE_STATE, &aeState, 1);
        reqMd.update(ANDROID_CONTROL_AF_STATE, &afState, 1);
        reqMd.update(ANDROID_CONTROL_AWB_STATE, &awbState, 1);
        reqMd.update(ANDROID_FLASH_STATE, &flashState, 1);
        reqMd.update(ANDROID_REQUEST_PIPELINE_DEPTH, &pipeDepth, 1);
        reqMd.update(ANDROID_STATISTICS_LENS_SHADING_MAP_MODE, &lsm, 1);
        reqMd.update(ANDROID_STATISTICS_SCENE_FLICKER, &flicker, 1);

        AidlCameraMetadata aidlRes;
        metadataToAidl(reqMd, &aidlRes);
        if (!aidlRes.metadata.empty() && mResFmq->availableToWrite() >= aidlRes.metadata.size() &&
            mResFmq->write(reinterpret_cast<int8_t*>(aidlRes.metadata.data()), aidlRes.metadata.size())) {
            res.fmqResultSize = static_cast<int64_t>(aidlRes.metadata.size());
        } else {
            res.fmqResultSize = 0;
            res.result = std::move(aidlRes);
        }

        std::vector<CaptureResult> results;
        results.push_back(std::move(res));
        mCallback->processCaptureResult(results);
    }

    void sendErrorResult(const QueuedReq& req) {
        NotifyMsg msg;
        msg.set<NotifyMsg::Tag::error>(ErrorMsg{
            .frameNumber = req.frameNumber,
            .errorStreamId = -1,
            .errorCode = ErrorCode::ERROR_REQUEST,
        });
        mCallback->notify({msg});

        CaptureResult res;
        res.frameNumber = req.frameNumber;
        res.partialResult = 0;
        res.inputBuffer.streamId = -1;
        res.outputBuffers.resize(req.buffers.size());
        for (size_t i = 0; i < req.buffers.size(); i++) {
            res.outputBuffers[i].streamId = req.buffers[i].streamId;
            res.outputBuffers[i].bufferId = req.buffers[i].bufferId;
            res.outputBuffers[i].status = BufferStatus::ERROR;
        }
        std::vector<CaptureResult> results;
        results.push_back(std::move(res));
        mCallback->processCaptureResult(results);
    }

    int mCamId;
    camera_device_t* mDev = nullptr;
    const gralloc_module_t* mGrallocMod = nullptr;
    alloc_device_t* mGrallocAlloc = nullptr;
    std::shared_ptr<ICameraDeviceCallback> mCallback;
    InternalPreviewWindow mWin{};

    std::unique_ptr<MetadataQueue> mReqFmq;
    std::unique_ptr<MetadataQueue> mResFmq;
    std::map<RequestTemplate, AidlCameraMetadata> mTemplates;
    std::vector<uint8_t> mLastSettings;

    std::mutex mSessionLock;
    std::map<int32_t, Stream> mStreams;
    std::map<int32_t, PixelFormat> mStreamOverrideFmt;
    bool mPreviewRunning = false;
    int32_t mPreviewW = 1280, mPreviewH = 720;
    int32_t mPictureW = 1920, mPictureH = 1080;
    int mJpegQuality = 90;
    int mJpegOrientation = 0;
    std::string mFlashMode = "off";

    std::mutex mBufCacheLock;
    std::map<std::pair<int32_t, int64_t>, native_handle_t*> mBufCache;

    std::mutex mFrameLock;
    std::condition_variable mFrameCv;
    std::vector<uint8_t> mLatestNv21;
    int mLatestW = 0, mLatestH = 0;
    uint64_t mFrameSeq = 0;

    std::mutex mJpegLock;
    std::condition_variable mJpegCv;
    std::vector<uint8_t> mJpegData;
    bool mJpegReady = false;

    std::mutex mReqLock;
    std::condition_variable mReqCv;
    std::deque<QueuedReq> mReqQueue;
    std::thread mWorker;
    std::atomic<bool> mClosed{false};
    std::atomic<bool> mFlushing{false};
    std::atomic<bool> mWorkerBusy{false};
    std::atomic<bool> mAfFocused{false};
};

// =========================================================================
// AIDL V1 ICameraDevice
// =========================================================================
class ExynosCameraDevice : public BnCameraDevice {
  public:
    ExynosCameraDevice(int camId, camera_module_t* camMod,
                       const gralloc_module_t* gmod, alloc_device_t* galloc)
        : mCamId(camId), mCamMod(camMod), mGrallocMod(gmod), mGrallocAlloc(galloc) {
        HelperCameraMetadata md;
        buildStaticCharacteristics(camId, &md);
        metadataToAidl(md, &mChars);
    }

    ndk::ScopedAStatus getCameraCharacteristics(AidlCameraMetadata* _aidl_return) override {
        *_aidl_return = mChars;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getPhysicalCameraCharacteristics(
            const std::string&, AidlCameraMetadata*) override {
        return fromStatus(Status::ILLEGAL_ARGUMENT);
    }

    ndk::ScopedAStatus getResourceCost(CameraResourceCost* _aidl_return) override {
        _aidl_return->resourceCost = 100;
        _aidl_return->conflictingDevices = {
            mCamId == 0 ? "device@1.1/internal/1" : "device@1.1/internal/0"
        };
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus isStreamCombinationSupported(
            const StreamConfiguration&, bool* _aidl_return) override {
        *_aidl_return = true;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus open(const std::shared_ptr<ICameraDeviceCallback>& in_callback,
                            std::shared_ptr<ICameraDeviceSession>* _aidl_return) override {
        if (!in_callback) return fromStatus(Status::ILLEGAL_ARGUMENT);
        char idStr[16];
        snprintf(idStr, sizeof(idStr), "%d", mCamId);
        std::lock_guard<std::mutex> hwLock(gCameraHwLock);
        hw_device_t* hwdev = nullptr;
        int rc = mCamMod->common.methods->open(&mCamMod->common, idStr, &hwdev);
        if (rc != 0 || !hwdev) {
            ALOGE("open(cam=%d) failed: rc=%d", mCamId, rc);
            return fromStatus(Status::INTERNAL_ERROR);
        }
        auto* dev = reinterpret_cast<camera_device_t*>(hwdev);
        *_aidl_return = ndk::SharedRefBase::make<ExynosCameraSession>(
            mCamId, dev, mGrallocMod, mGrallocAlloc, in_callback);
        ALOGI("open(cam=%d): AIDL session created successfully", mCamId);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus openInjectionSession(
            const std::shared_ptr<ICameraDeviceCallback>&,
            std::shared_ptr<ICameraInjectionSession>* _aidl_return) override {
        *_aidl_return = nullptr;
        return fromStatus(Status::OPERATION_NOT_SUPPORTED);
    }

    ndk::ScopedAStatus setTorchMode(bool in_on) override {
        if (mCamId != 0) return fromStatus(Status::OPERATION_NOT_SUPPORTED);
        std::ofstream f("/sys/class/camera/flash/rear_flash");
        if (!f.is_open()) return fromStatus(Status::OPERATION_NOT_SUPPORTED);
        f << (in_on ? "1" : "0") << std::endl;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus turnOnTorchWithStrengthLevel(int32_t) override {
        return fromStatus(Status::OPERATION_NOT_SUPPORTED);
    }

    ndk::ScopedAStatus getTorchStrengthLevel(int32_t* _aidl_return) override {
        *_aidl_return = 0;
        return fromStatus(Status::OPERATION_NOT_SUPPORTED);
    }

  private:
    int mCamId;
    camera_module_t* mCamMod;
    const gralloc_module_t* mGrallocMod;
    alloc_device_t* mGrallocAlloc;
    AidlCameraMetadata mChars;
};

// =========================================================================
// AIDL V1 ICameraProvider
// =========================================================================
class ExynosCameraProvider : public BnCameraProvider {
  public:
    ExynosCameraProvider() {
        const hw_module_t* gmod = nullptr;
        if (hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &gmod) == 0 && gmod) {
            mGrallocMod = reinterpret_cast<const gralloc_module_t*>(gmod);
            gralloc_open(gmod, &mGrallocAlloc);
        }
        const hw_module_t* cmod = nullptr;
        if (hw_get_module(CAMERA_HARDWARE_MODULE_ID, &cmod) == 0 && cmod) {
            mCamMod = reinterpret_cast<camera_module_t*>(const_cast<hw_module_t*>(cmod));
            mNumCameras = mCamMod->get_number_of_cameras();
            ALOGI("Loaded Exynos HAL1 module %s, num_cameras=%d", cmod->name, mNumCameras);
        } else {
            ALOGE("Failed to load camera.universal5420.so!");
        }
    }

    ~ExynosCameraProvider() override {
        if (mGrallocAlloc) gralloc_close(mGrallocAlloc);
    }

    ndk::ScopedAStatus setCallback(
            const std::shared_ptr<ICameraProviderCallback>& in_callback) override {
        mCallback = in_callback;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getVendorTags(std::vector<VendorTagSection>* _aidl_return) override {
        _aidl_return->clear();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCameraIdList(std::vector<std::string>* _aidl_return) override {
        _aidl_return->clear();
        for (int i = 0; i < mNumCameras; i++) {
            _aidl_return->push_back("device@1.1/internal/" + std::to_string(i));
        }
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getCameraDeviceInterface(
            const std::string& in_cameraDeviceName,
            std::shared_ptr<ICameraDevice>* _aidl_return) override {
        if (!mCamMod || !mGrallocAlloc) return fromStatus(Status::INTERNAL_ERROR);
        int camId = -1;
        auto pos = in_cameraDeviceName.rfind('/');
        if (pos != std::string::npos) {
            camId = atoi(in_cameraDeviceName.substr(pos + 1).c_str());
        }
        if (camId < 0 || camId >= mNumCameras) {
            return fromStatus(Status::ILLEGAL_ARGUMENT);
        }
        *_aidl_return = ndk::SharedRefBase::make<ExynosCameraDevice>(
            camId, mCamMod, mGrallocMod, mGrallocAlloc);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus notifyDeviceStateChange(int64_t) override {
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getConcurrentCameraIds(
            std::vector<ConcurrentCameraIdCombination>* _aidl_return) override {
        _aidl_return->clear();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus isConcurrentStreamCombinationSupported(
            const std::vector<CameraIdAndStreamCombination>&, bool* _aidl_return) override {
        *_aidl_return = false;
        return ndk::ScopedAStatus::ok();
    }

  private:
    camera_module_t* mCamMod = nullptr;
    const gralloc_module_t* mGrallocMod = nullptr;
    alloc_device_t* mGrallocAlloc = nullptr;
    int mNumCameras = 0;
    std::shared_ptr<ICameraProviderCallback> mCallback;
};

}  // namespace

int main() {
    ALOGI("Exynos 5420 AIDL Camera Provider service starting...");
    ABinderProcess_setThreadPoolMaxThreadCount(6);

    auto provider = ndk::SharedRefBase::make<ExynosCameraProvider>();
    const std::string instance = std::string(ExynosCameraProvider::descriptor) + "/internal/0";
    binder_status_t st = AServiceManager_addService(provider->asBinder().get(), instance.c_str());
    if (st != STATUS_OK) {
        ALOGE("AServiceManager_addService(%s) failed: %d", instance.c_str(), st);
        return EXIT_FAILURE;
    }
    ALOGI("Registered %s successfully!", instance.c_str());
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
