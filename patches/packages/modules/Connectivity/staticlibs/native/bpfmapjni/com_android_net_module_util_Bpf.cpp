#include <errno.h>
#include <fcntl.h>
#include <linux/pfkeyv2.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <jni.h>
#include <nativehelper/JNIHelp.h>
#include <nativehelper/ScopedLocalRef.h>

#include "nativehelper/scoped_primitive_array.h"
#include "nativehelper/scoped_utf_chars.h"

#include <android-base/unique_fd.h>
#include "BpfSyscallWrappers.h"
#include "bpf/KernelUtils.h"

namespace android {

using ::android::base::unique_fd;

namespace {

struct FakeEntry {
    uint8_t* key;
    size_t keyLen;
    uint8_t* val;
    size_t valLen;
};

struct FakeMap {
    char* path;
    int keySize;
    int valueSize;
    FakeEntry* entries;
    size_t count;
    size_t cap;
};

struct FakeFdBinding {
    int fd;
    FakeMap* map;
};

pthread_mutex_t gFakeLock = PTHREAD_MUTEX_INITIALIZER;
FakeMap** gFakeMaps = nullptr;
size_t gFakeMapCount = 0;
size_t gFakeMapCap = 0;

FakeFdBinding* gFakeFds = nullptr;
size_t gFakeFdCount = 0;
size_t gFakeFdCap = 0;

bool isFakeKernel() {
    return !bpf::isAtLeastKernelVersion(4, 9);
}

int fakeKeyCmp(const uint8_t* a, size_t aLen, const uint8_t* b, size_t bLen) {
    size_t minLen = aLen < bLen ? aLen : bLen;
    if (minLen > 0) {
        int c = memcmp(a, b, minLen);
        if (c != 0) return c;
    }
    if (aLen < bLen) return -1;
    if (aLen > bLen) return 1;
    return 0;
}

FakeMap* fakeGetOrCreateMapLocked(const char* path, int keySize, int valueSize) {
    const char* p = path ? path : "";
    for (size_t i = 0; i < gFakeMapCount; ++i) {
        if (strcmp(gFakeMaps[i]->path, p) == 0) {
            gFakeMaps[i]->keySize = keySize;
            gFakeMaps[i]->valueSize = valueSize;
            return gFakeMaps[i];
        }
    }
    if (gFakeMapCount == gFakeMapCap) {
        size_t newCap = gFakeMapCap ? gFakeMapCap * 2 : 16;
        FakeMap** grown = static_cast<FakeMap**>(realloc(gFakeMaps, newCap * sizeof(FakeMap*)));
        if (!grown) return nullptr;
        gFakeMaps = grown;
        gFakeMapCap = newCap;
    }
    FakeMap* fm = static_cast<FakeMap*>(calloc(1, sizeof(FakeMap)));
    if (!fm) return nullptr;
    fm->path = strdup(p);
    if (!fm->path) {
        free(fm);
        return nullptr;
    }
    fm->keySize = keySize;
    fm->valueSize = valueSize;
    gFakeMaps[gFakeMapCount++] = fm;
    return fm;
}

bool fakeBindFdLocked(int fd, FakeMap* fm) {
    for (size_t i = 0; i < gFakeFdCount; ++i) {
        if (gFakeFds[i].fd == fd) {
            gFakeFds[i].map = fm;
            return true;
        }
    }
    if (gFakeFdCount == gFakeFdCap) {
        size_t newCap = gFakeFdCap ? gFakeFdCap * 2 : 16;
        FakeFdBinding* grown = static_cast<FakeFdBinding*>(
                realloc(gFakeFds, newCap * sizeof(FakeFdBinding)));
        if (!grown) return false;
        gFakeFds = grown;
        gFakeFdCap = newCap;
    }
    gFakeFds[gFakeFdCount].fd = fd;
    gFakeFds[gFakeFdCount].map = fm;
    ++gFakeFdCount;
    return true;
}

FakeMap* fakeFindMapByFdLocked(int fd) {
    for (size_t i = 0; i < gFakeFdCount; ++i) {
        if (gFakeFds[i].fd == fd) return gFakeFds[i].map;
    }
    return nullptr;
}

// Returns index of exact match if found (setting *exact = true),
// or insertion index (first entry > key) if not found (*exact = false).
size_t fakeLowerBoundLocked(const FakeMap* fm, const uint8_t* key, size_t keyLen, bool* exact) {
    size_t lo = 0;
    size_t hi = fm->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = fakeKeyCmp(fm->entries[mid].key, fm->entries[mid].keyLen, key, keyLen);
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    *exact = (lo < fm->count) &&
             (fakeKeyCmp(fm->entries[lo].key, fm->entries[lo].keyLen, key, keyLen) == 0);
    return lo;
}

int fakeWriteLocked(FakeMap* fm, const uint8_t* key, size_t keyLen,
                    const uint8_t* val, size_t valLen, int flags) {
    bool exact = false;
    size_t idx = fakeLowerBoundLocked(fm, key, keyLen, &exact);
    if (flags == BPF_NOEXIST && exact) return EEXIST;
    if (flags == BPF_EXIST && !exact) return ENOENT;

    uint8_t* newVal = static_cast<uint8_t*>(malloc(valLen ? valLen : 1));
    if (!newVal) return ENOMEM;
    if (valLen > 0) memcpy(newVal, val, valLen);

    if (exact) {
        free(fm->entries[idx].val);
        fm->entries[idx].val = newVal;
        fm->entries[idx].valLen = valLen;
        return 0;
    }

    uint8_t* newKey = static_cast<uint8_t*>(malloc(keyLen ? keyLen : 1));
    if (!newKey) {
        free(newVal);
        return ENOMEM;
    }
    if (keyLen > 0) memcpy(newKey, key, keyLen);

    if (fm->count == fm->cap) {
        size_t newCap = fm->cap ? fm->cap * 2 : 16;
        FakeEntry* grown = static_cast<FakeEntry*>(
                realloc(fm->entries, newCap * sizeof(FakeEntry)));
        if (!grown) {
            free(newKey);
            free(newVal);
            return ENOMEM;
        }
        fm->entries = grown;
        fm->cap = newCap;
    }
    if (idx < fm->count) {
        memmove(&fm->entries[idx + 1], &fm->entries[idx],
                (fm->count - idx) * sizeof(FakeEntry));
    }
    fm->entries[idx].key = newKey;
    fm->entries[idx].keyLen = keyLen;
    fm->entries[idx].val = newVal;
    fm->entries[idx].valLen = valLen;
    ++fm->count;
    return 0;
}

bool fakeDeleteLocked(FakeMap* fm, const uint8_t* key, size_t keyLen) {
    bool exact = false;
    size_t idx = fakeLowerBoundLocked(fm, key, keyLen, &exact);
    if (!exact) return false;
    free(fm->entries[idx].key);
    free(fm->entries[idx].val);
    if (idx + 1 < fm->count) {
        memmove(&fm->entries[idx], &fm->entries[idx + 1],
                (fm->count - idx - 1) * sizeof(FakeEntry));
    }
    --fm->count;
    return true;
}

}  // namespace

static jint com_android_net_module_util_BpfMap_nativeBpfFdGet(JNIEnv *env, jclass clazz,
        jstring path, jint mode, jint keySize, jint valueSize) {
    ScopedUtfChars pathname(env, path);

    if (isFakeKernel()) {
        int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            jniThrowErrnoException(env, "nativeBpfFdGet", errno);
            return -1;
        }
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeGetOrCreateMapLocked(pathname.c_str(), keySize, valueSize);
        bool ok = fm && fakeBindFdLocked(fd, fm);
        pthread_mutex_unlock(&gFakeLock);
        if (!ok) {
            close(fd);
            jniThrowErrnoException(env, "nativeBpfFdGet", ENOMEM);
            return -1;
        }
        return fd;
    }

    unique_fd fd;
    switch (mode) {
      case 0:
        fd.reset(bpf::mapRetrieveRW(pathname.c_str()));
        break;
      case BPF_F_RDONLY:
        fd.reset(bpf::mapRetrieveRO(pathname.c_str()));
        break;
      case BPF_F_WRONLY:
        fd.reset(bpf::mapRetrieveWO(pathname.c_str()));
        break;
      case BPF_F_RDONLY|BPF_F_WRONLY:
        fd.reset(bpf::mapRetrieveExclusiveRW(pathname.c_str()));
        break;
      default:
        errno = EINVAL;
        break;
    }

    if (!fd.ok()) {
        jniThrowErrnoException(env, "nativeBpfFdGet", errno);
        return -1;
    }

    if (bpf::isAtLeastKernelVersion(4, 14)) {
        if (bpf::bpfGetFdKeySize(fd) != keySize) {
            jniThrowErrnoException(env, "nativeBpfFdGet KeySize", EBADFD);
            return -1;
        }
        if (bpf::bpfGetFdValueSize(fd) != valueSize) {
            jniThrowErrnoException(env, "nativeBpfFdGet ValueSize", EBADFD);
            return -1;
        }
    }

    return fd.release();
}

static void com_android_net_module_util_BpfMap_nativeWriteToMapEntry(JNIEnv *env, jobject self,
        jint fd, jbyteArray key, jbyteArray value, jint flags) {
    ScopedByteArrayRO keyRO(env, key);
    ScopedByteArrayRO valueRO(env, value);

    if (isFakeKernel()) {
        if (!keyRO.get() || !valueRO.get()) return;
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        int err = 0;
        if (fm) {
            err = fakeWriteLocked(
                    fm,
                    reinterpret_cast<const uint8_t*>(keyRO.get()), keyRO.size(),
                    reinterpret_cast<const uint8_t*>(valueRO.get()), valueRO.size(),
                    static_cast<int>(flags));
        }
        pthread_mutex_unlock(&gFakeLock);
        if (err) jniThrowErrnoException(env, "nativeWriteToMapEntry", err);
        return;
    }

    int ret = bpf::writeToMapEntry(static_cast<int>(fd), keyRO.get(), valueRO.get(),
            static_cast<int>(flags));
    if (ret) jniThrowErrnoException(env, "nativeWriteToMapEntry", errno);
}

static jboolean throwIfNotEnoent(JNIEnv *env, const char* functionName, int ret, int err) {
    if (ret == 0) return true;
    if (err != ENOENT) jniThrowErrnoException(env, functionName, err);
    return false;
}

static jboolean com_android_net_module_util_BpfMap_nativeDeleteMapEntry(JNIEnv *env, jobject self,
        jint fd, jbyteArray key) {
    ScopedByteArrayRO keyRO(env, key);

    if (isFakeKernel()) {
        if (!keyRO.get()) return false;
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        bool removed = fm ? fakeDeleteLocked(
                fm, reinterpret_cast<const uint8_t*>(keyRO.get()), keyRO.size()) : false;
        pthread_mutex_unlock(&gFakeLock);
        return removed;
    }

    int ret = bpf::deleteMapEntry(static_cast<int>(fd), keyRO.get());
    return throwIfNotEnoent(env, "nativeDeleteMapEntry", ret, errno);
}

static jboolean com_android_net_module_util_BpfMap_nativeGetNextMapKey(JNIEnv *env, jobject self,
        jint fd, jbyteArray key, jbyteArray nextKey) {
    ScopedByteArrayRW nextKeyRW(env, nextKey);

    if (isFakeKernel()) {
        if (!nextKeyRW.get()) return false;
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        bool found = false;
        if (fm && fm->count > 0) {
            size_t idx = 0;
            if (key != nullptr) {
                ScopedByteArrayRO keyRO(env, key);
                if (!keyRO.get()) {
                    pthread_mutex_unlock(&gFakeLock);
                    return false;
                }
                bool exact = false;
                idx = fakeLowerBoundLocked(
                        fm, reinterpret_cast<const uint8_t*>(keyRO.get()), keyRO.size(), &exact);
                if (exact) ++idx;
            }
            if (idx < fm->count) {
                size_t copyLen = fm->entries[idx].keyLen < nextKeyRW.size()
                                         ? fm->entries[idx].keyLen
                                         : nextKeyRW.size();
                if (copyLen > 0) memcpy(nextKeyRW.get(), fm->entries[idx].key, copyLen);
                found = true;
            }
        }
        pthread_mutex_unlock(&gFakeLock);
        return found;
    }

    int ret;
    if (key == nullptr) {
        ret = bpf::getFirstMapKey(static_cast<int>(fd), nextKeyRW.get());
    } else {
        ScopedByteArrayRO keyRO(env, key);
        ret = bpf::getNextMapKey(static_cast<int>(fd), keyRO.get(), nextKeyRW.get());
    }
    return throwIfNotEnoent(env, "nativeGetNextMapKey", ret, errno);
}

static jboolean com_android_net_module_util_BpfMap_nativeFindMapEntry(JNIEnv *env, jobject self,
        jint fd, jbyteArray key, jbyteArray value) {
    ScopedByteArrayRO keyRO(env, key);
    ScopedByteArrayRW valueRW(env, value);

    if (isFakeKernel()) {
        if (!keyRO.get() || !valueRW.get()) return false;
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        bool found = false;
        if (fm) {
            bool exact = false;
            size_t idx = fakeLowerBoundLocked(
                    fm, reinterpret_cast<const uint8_t*>(keyRO.get()), keyRO.size(), &exact);
            if (exact) {
                size_t copyLen = fm->entries[idx].valLen < valueRW.size()
                                         ? fm->entries[idx].valLen
                                         : valueRW.size();
                if (copyLen > 0) memcpy(valueRW.get(), fm->entries[idx].val, copyLen);
                found = true;
            }
        }
        pthread_mutex_unlock(&gFakeLock);
        return found;
    }

    int ret = bpf::findMapEntry(static_cast<int>(fd), keyRO.get(), valueRW.get());
    return throwIfNotEnoent(env, "nativeFindMapEntry", ret, errno);
}

static jint com_android_net_module_util_BpfMap_nativeSynchronizeKernelRCU(JNIEnv *env,
                                                                          jclass clazz) {
    if (isFakeKernel()) return 0;
    const int pfSocket = socket(AF_KEY, SOCK_RAW | SOCK_CLOEXEC, PF_KEY_V2);
    if (pfSocket < 0) return -errno;
    if (close(pfSocket)) return -errno;
    return 0;
}

static jint com_android_net_module_util_BpfBitmap_nativeGet(jint fd, jint index) {
    if (index < 0) return -EINVAL;

    const uint32_t key = index >> 6;
    const uint32_t subkey = index & 63;
    uint64_t value = 0;

    if (isFakeKernel()) {
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        if (fm) {
            bool exact = false;
            size_t idx = fakeLowerBoundLocked(
                    fm, reinterpret_cast<const uint8_t*>(&key), sizeof(key), &exact);
            if (exact && fm->entries[idx].valLen >= sizeof(value)) {
                memcpy(&value, fm->entries[idx].val, sizeof(value));
            }
        }
        pthread_mutex_unlock(&gFakeLock);
        return (value >> subkey) & 1;
    }

    if (bpf::findMapEntry(fd, &key, &value)) {
        return (errno == ENOENT) ? 0 : -errno;
    }
    return (value >> subkey) & 1;
}

static jint com_android_net_module_util_BpfBitmap_nativeSet(jint fd, jint index, jboolean set) {
    if (index < 0) return -EINVAL;

    const uint32_t key = index >> 6;
    const uint32_t subkey = index & 63;
    uint64_t value = 0;
    const uint64_t mask = 1uLL << subkey;

    if (isFakeKernel()) {
        pthread_mutex_lock(&gFakeLock);
        FakeMap* fm = fakeFindMapByFdLocked(static_cast<int>(fd));
        int err = 0;
        if (fm) {
            bool exact = false;
            size_t idx = fakeLowerBoundLocked(
                    fm, reinterpret_cast<const uint8_t*>(&key), sizeof(key), &exact);
            if (exact && fm->entries[idx].valLen >= sizeof(value)) {
                memcpy(&value, fm->entries[idx].val, sizeof(value));
            }
            if (set) value |= mask;
            else value &= ~mask;
            err = fakeWriteLocked(fm,
                                  reinterpret_cast<const uint8_t*>(&key), sizeof(key),
                                  reinterpret_cast<const uint8_t*>(&value), sizeof(value),
                                  BPF_ANY);
        }
        pthread_mutex_unlock(&gFakeLock);
        return -err;
    }

    if (bpf::findMapEntry(fd, &key, &value) && errno != ENOENT) return -errno;
    if (set) value |= mask;
    else value &= ~mask;
    if (bpf::writeToMapEntry(fd, &key, &value, BPF_ANY)) return -errno;
    return 0;
}

static const JNINativeMethod gBpfMapMethods[] = {
    { "nativeBpfFdGet", "(Ljava/lang/String;III)I",
        (void*) com_android_net_module_util_BpfMap_nativeBpfFdGet },
    { "nativeWriteToMapEntry", "(I[B[BI)V",
        (void*) com_android_net_module_util_BpfMap_nativeWriteToMapEntry },
    { "nativeDeleteMapEntry", "(I[B)Z",
        (void*) com_android_net_module_util_BpfMap_nativeDeleteMapEntry },
    { "nativeGetNextMapKey", "(I[B[B)Z",
        (void*) com_android_net_module_util_BpfMap_nativeGetNextMapKey },
    { "nativeFindMapEntry", "(I[B[B)Z",
        (void*) com_android_net_module_util_BpfMap_nativeFindMapEntry },
    { "nativeSynchronizeKernelRCU", "()I",
        (void*) com_android_net_module_util_BpfMap_nativeSynchronizeKernelRCU },
};

int register_com_android_net_module_util_BpfMap(JNIEnv* env, char const* class_name) {
    return jniRegisterNativeMethods(env, class_name, gBpfMapMethods, NELEM(gBpfMapMethods));
}

static const JNINativeMethod gBpfBitmapMethods[] = {
    { "nativeGet", "(II)I", (void*)com_android_net_module_util_BpfBitmap_nativeGet },
    { "nativeSet", "(IIZ)I", (void*)com_android_net_module_util_BpfBitmap_nativeSet },
};

int register_com_android_net_module_util_BpfBitmap(JNIEnv* env, char const* class_name) {
    return jniRegisterNativeMethods(env, class_name, gBpfBitmapMethods, NELEM(gBpfBitmapMethods));
}

}; // namespace android
