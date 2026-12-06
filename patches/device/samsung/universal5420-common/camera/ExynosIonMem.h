#pragma once

#include <errno.h>
#include <fcntl.h>
#include <hardware/camera.h>
#include <log/log.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace exynos_cam {

struct IonAllocationData {
    size_t len;
    size_t align;
    unsigned int heap_id_mask;
    unsigned int flags;
    int handle;
};

struct IonFdData {
    int handle;
    int fd;
};

struct IonHandleData {
    int handle;
};

constexpr unsigned long kIonIocAlloc = 0xc0144900UL;
constexpr unsigned long kIonIocFree  = 0xc0044901UL;
constexpr unsigned long kIonIocShare = 0xc0084904UL;

struct IonCamMem {
    camera_memory_t base;
    int fd;
    void* ptr;
    size_t size;
    bool is_ion;
};

inline int alloc_ion_dmabuf(size_t size) {
    int ion_fd = open("/dev/ion", O_RDWR | O_CLOEXEC);
    if (ion_fd < 0) {
        ALOGE("ExynosIonMem: open(/dev/ion) failed: %s", strerror(errno));
        return -1;
    }
    IonAllocationData alloc{};
    alloc.len = (size + 0xfffU) & ~0xfffU;
    if (alloc.len == 0) alloc.len = 4096;
    alloc.align = 0;
    alloc.heap_id_mask = 1;
    alloc.flags = 7;
    alloc.handle = 0;

    if (ioctl(ion_fd, kIonIocAlloc, &alloc) < 0) {
        alloc.flags = 1;
        if (ioctl(ion_fd, kIonIocAlloc, &alloc) < 0) {
            ALOGE("ExynosIonMem: ION_IOC_ALLOC(%zu) failed: %s", size, strerror(errno));
            close(ion_fd);
            return -1;
        }
    }

    IonFdData share{};
    share.handle = alloc.handle;
    share.fd = 0;
    int share_rc = ioctl(ion_fd, kIonIocShare, &share);

    IonHandleData free_data{};
    free_data.handle = alloc.handle;
    ioctl(ion_fd, kIonIocFree, &free_data);
    close(ion_fd);

    if (share_rc < 0 || share.fd < 0) {
        ALOGE("ExynosIonMem: ION_IOC_SHARE failed: %s", strerror(errno));
        return -1;
    }
    return share.fd;
}

inline void ion_cam_mem_release(camera_memory_t* mem) {
    if (!mem) return;
    auto* im = reinterpret_cast<IonCamMem*>(mem);
    if (im->is_ion) {
        if (im->ptr && im->ptr != MAP_FAILED) {
            munmap(im->ptr, im->size);
        }
        if (im->fd >= 0) {
            close(im->fd);
        }
    } else {
        free(im->ptr);
    }
    delete im;
}

inline camera_memory_t* ion_request_memory(int fd, size_t buf_size, unsigned int num_bufs, void* user) {
    auto* im = new IonCamMem{};
    im->fd = -1;
    size_t total = buf_size * num_bufs;
    if (total == 0) total = 4096;
    im->size = total;

    int dma_fd = (fd >= 0) ? dup(fd) : alloc_ion_dmabuf(total);
    if (dma_fd >= 0) {
        void* ptr = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, dma_fd, 0);
        if (ptr != MAP_FAILED) {
            im->is_ion = true;
            im->fd = dma_fd;
            im->ptr = ptr;
            if (user != nullptr) {
                *reinterpret_cast<int*>(user) = dma_fd;
            }
            im->base.data = ptr;
            im->base.size = total;
            im->base.handle = im;
            im->base.release = ion_cam_mem_release;
            return &im->base;
        }
        ALOGE("ExynosIonMem: mmap(fd=%d, size=%zu) failed: %s", dma_fd, total, strerror(errno));
        close(dma_fd);
    }
    im->ptr = calloc(1, total);
    im->is_ion = false;
    im->base.data = im->ptr;
    im->base.size = total;
    im->base.handle = im;
    im->base.release = ion_cam_mem_release;
    return &im->base;
}

}  // namespace exynos_cam
