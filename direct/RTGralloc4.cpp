/*
 * Copyright 2023 Rockchip Electronics Co. LTD
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.00
 *
 */

//#define LOG_NDEBUG 0
#define LOG_TAG "RTGralloc4"
#include <utils/Log.h>

#include "RTGralloc4.h"

#include <android/hardware/graphics/mapper/4.0/IMapper.h>
#include <gralloctypes/Gralloc4.h>
#include <utils/Errors.h>

using android::status_t;

using android::hardware::graphics::mapper::V4_0::Error;
using android::hardware::graphics::mapper::V4_0::IMapper;
using android::hardware::hidl_vec;

using android::gralloc4::MetadataType_Width;
using android::gralloc4::decodeWidth;
using android::gralloc4::MetadataType_Height;
using android::gralloc4::decodeHeight;
using android::gralloc4::MetadataType_PixelFormatRequested;
using android::gralloc4::decodePixelFormatRequested;
using android::gralloc4::MetadataType_AllocationSize;
using android::gralloc4::decodeAllocationSize;
using android::gralloc4::MetadataType_PlaneLayouts;
using android::gralloc4::decodePlaneLayouts;
using android::gralloc4::MetadataType_Usage;
using android::gralloc4::decodeUsage;
using android::gralloc4::MetadataType_BufferId;
using android::gralloc4::decodeBufferId;

using android::hardware::graphics::common::V1_2::PixelFormat;
using aidl::android::hardware::graphics::common::Dataspace;
using aidl::android::hardware::graphics::common::PlaneLayout;

//#ifdef USE_HARDWARE_ROCKCHIP
//#include <hardware/hardware_rockchip.h>
//#endif

#define HAL_PIXEL_FORMAT_YCrCb_NV12_10      0x17

#define GRALLOC_ARM_METADATA_TYPE_NAME "arm.graphics.ArmMetadataType"
const static IMapper::MetadataType ArmMetadataType_PLANE_FDS {
    GRALLOC_ARM_METADATA_TYPE_NAME,
    1
};

static IMapper &get_service()
{
    static android::sp<IMapper> cached_service = IMapper::getService();
    return *cached_service;
}

template <typename T>
static int get_metadata(IMapper &mapper, buffer_handle_t handle, IMapper::MetadataType type,
                        status_t (*decode)(const hidl_vec<uint8_t> &, T *), T *value)
{
    void *handle_arg = const_cast<native_handle_t *>(handle);
    assert(handle_arg);
    assert(value);
    assert(decode);

    int err = 0;
    mapper.get(handle_arg, type, [&err, value, decode](Error error, const hidl_vec<uint8_t> &metadata)
                {
                    if (error != Error::NONE) {
                        err = android::BAD_VALUE;
                        return;
                    }
                    err = decode(metadata, value);
                });
    return err;
}

status_t static decodeArmPlaneFds(const hidl_vec<uint8_t>& input, std::vector<int64_t>* fds)
{
    assert (fds != nullptr);
    int64_t size = 0;

    memcpy(&size, input.data(), sizeof(int64_t));
    if (size < 0) {
        return android::BAD_VALUE;
    }

    fds->resize(size);

    const uint8_t *tmp = input.data() + sizeof(int64_t);
    memcpy(fds->data(), tmp, sizeof(int64_t) * size);

    return android::NO_ERROR;
}

/* ---------------------------------------------------------------------------------------------------------
 * Static Functions Implementation
 * ---------------------------------------------------------------------------------------------------------
 */

int32_t RTGralloc4::getShareFd(buffer_handle_t handle) {
    auto &mapper = get_service();
    std::vector<int64_t> fds;

    int err = get_metadata(mapper, handle, ArmMetadataType_PLANE_FDS, decodeArmPlaneFds, &fds);
    if (err != android::OK) {
        ALOGE("Failed to get plane_fds. err : %d", err);
        return -1;
    }

    return (int32_t)(fds[0]);
}

int32_t RTGralloc4::getWidth(buffer_handle_t handle) {
    auto &mapper = get_service();
    uint64_t width = 0;

    int err = get_metadata(mapper, handle, MetadataType_Width, decodeWidth, &width);
    if (err != android::OK) {
        ALOGE("Failed to get width. err : %d", err);
        return -1;
    }

    return (uint32_t)width;
}

int32_t RTGralloc4::getHeight(buffer_handle_t handle) {
    auto &mapper = get_service();
    uint64_t height = 0;

    int err = get_metadata(mapper, handle, MetadataType_Height, decodeHeight, &height);
    if (err != android::OK) {
        ALOGE("Failed to get height. err : %d", err);
        return -1;
    }

    return (int32_t)height;
}

int32_t RTGralloc4::getFormatRequested(buffer_handle_t handle) {
    auto &mapper = get_service();
    PixelFormat format;

    int err = get_metadata(mapper, handle,
            MetadataType_PixelFormatRequested, decodePixelFormatRequested, &format);
    if (err != android::OK) {
        ALOGE("Failed to get pixel_format_requested. err : %d", err);
        return -1;
    }

    return (int32_t)format;
}

int32_t RTGralloc4::getAllocationSize(buffer_handle_t handle) {
    auto &mapper = get_service();
    uint64_t size = 0;

    int err = get_metadata(mapper, handle, MetadataType_AllocationSize, decodeAllocationSize, &size);
    if (err != android::OK) {
        ALOGE("Failed to get allocation_size. err : %d", err);
        return -1;
    }

    return (int32_t)size;
}

int32_t RTGralloc4::getPixelStride(buffer_handle_t handle) {
    auto &mapper = get_service();
    std::vector<PlaneLayout> layouts;
    int32_t formatRequested = 0;

    formatRequested = getFormatRequested(handle);
    if (formatRequested < 0) {
        ALOGE("err formatRequested: %d", formatRequested);
        return -1;
    }

    if (formatRequested != HAL_PIXEL_FORMAT_YCrCb_NV12_10) {
        int err = get_metadata(mapper, handle,
                MetadataType_PlaneLayouts, decodePlaneLayouts, &layouts);
        if (err != android::OK || layouts.size() < 1) {
            ALOGE("Failed to get plane layouts. err : %d", err);
            return err;
        }

        if (layouts.size() > 1) {
            ALOGW("it's not reasonable to get global pixel_stride with planes more than 1.");
        }

        return (int32_t)(layouts[0].widthInSamples);
    } else {
        int32_t width = getWidth(handle);
        if (width <= 0) {
            ALOGE("err width : %d", width);
            return -1;
        }

        return width;
    }
}

int32_t RTGralloc4::getByteStride(buffer_handle_t handle) {
    auto &mapper = get_service();
    std::vector<PlaneLayout> layouts;
    int32_t formatRequested = 0;

    formatRequested = getFormatRequested(handle);
    if (formatRequested < 0) {
        ALOGE("err formatRequested: %d", formatRequested);
        return -1;
    }

    if (formatRequested != HAL_PIXEL_FORMAT_YCrCb_NV12_10) {
        int err = get_metadata(mapper, handle,
                MetadataType_PlaneLayouts, decodePlaneLayouts, &layouts);
        if (err != android::OK || layouts.size() < 1) {
            ALOGE("Failed to get plane layouts. err : %d", err);
            return err;
        }

        if (layouts.size() > 1) {
            ALOGW("it's not reasonable to get global pixel_stride with planes more than 1.");
        }

        return (int32_t)(layouts[0].strideInBytes);
    } else {
        int32_t width = getWidth(handle);
        if (width <= 0) {
            ALOGE("err width : %d", width);
            return -1;
        }

        return width;
    }
}

uint64_t RTGralloc4::getUsage(buffer_handle_t handle) {
    auto &mapper = get_service();
    uint64_t usage = 0;

    int err = get_metadata(mapper, handle, MetadataType_Usage, decodeUsage, &usage);
    if (err != android::OK) {
        ALOGE("Failed to get usage. err : %d", err);
        return 0;
    }

    return usage;
}

uint64_t RTGralloc4::getBufferId(buffer_handle_t handle) {
    auto &mapper = get_service();
    uint64_t id = 0;

    int err = get_metadata(mapper, handle, MetadataType_BufferId, decodeBufferId, &id);
    if (err != android::OK) {
        ALOGE("Failed to get buffer id. err : %d", err);
        return 0;
    }

    return id;
}

int32_t RTGralloc4::setDynamicHdrMeta(buffer_handle_t handle, int64_t offset) {
    (void)handle;
    (void)offset;
    ALOGE("not implement");
    return -1;
}

int64_t RTGralloc4::getDynamicHdrMeta(buffer_handle_t handle) {
    (void)handle;
    ALOGE("not implement");
    return -1;
}

int32_t RTGralloc4::mapScaleMeta(
        buffer_handle_t handle, metadata_for_rkvdec_scaling_t** metadata) {
    (void)handle;
    (void)metadata;
    ALOGE("not implement");
    return -1;
}

int32_t RTGralloc4::unmapScaleMeta(buffer_handle_t handle) {
    (void)handle;
    ALOGE("not implement");
    return -1;
}

