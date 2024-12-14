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
 * limitations under the License.
 *
 */

//#define LOG_NDEBUG 0
#define LOG_TAG "RTGrallocOps"
#include <utils/Log.h>

#include "RTGrallocOps.h"
#include "RTGrallocOrigin.h"
#if PLATFORM_VERSION >= 11
#include "RTGralloc4.h"
#endif
#include "RTChips.h"

namespace android {

RTGrallocOps::RTGrallocOps() {
#if PLATFORM_VERSION >= 11
    if (RTChipCapDef::get()->getGrallocVersion() == 4) {
        mGrallocOps = RTGralloc4::getInstance();
    } else {
        mGrallocOps = RTGrallocOrigin::getInstance();
    }
#else
    mGrallocOps = RTGrallocOrigin::getInstance();
#endif
}

RTGrallocOps::~RTGrallocOps() {
}

int32_t RTGrallocOps::getShareFd(buffer_handle_t handle) {
    return mGrallocOps->getShareFd(handle);
}

int32_t RTGrallocOps::getWidth(buffer_handle_t handle) {
    return mGrallocOps->getWidth(handle);
}

int32_t RTGrallocOps::getHeight(buffer_handle_t handle) {
    return mGrallocOps->getHeight(handle);
}

int32_t RTGrallocOps::getFormatRequested(buffer_handle_t handle) {
    return mGrallocOps->getFormatRequested(handle);
}

int32_t RTGrallocOps::getAllocationSize(buffer_handle_t handle) {
    return mGrallocOps->getAllocationSize(handle);
}

int32_t RTGrallocOps::getPixelStride(buffer_handle_t handle) {
    return mGrallocOps->getPixelStride(handle);
}

int32_t RTGrallocOps::getByteStride(buffer_handle_t handle) {
    return mGrallocOps->getByteStride(handle);
}

uint64_t RTGrallocOps::getUsage(buffer_handle_t handle) {
    return mGrallocOps->getUsage(handle);
}

uint64_t RTGrallocOps::getBufferId(buffer_handle_t handle) {
    return mGrallocOps->getBufferId(handle);
}

int32_t RTGrallocOps::setDynamicHdrMeta(buffer_handle_t handle, int64_t offset) {
    return mGrallocOps->setDynamicHdrMeta(handle, offset);
}

int64_t RTGrallocOps::getDynamicHdrMeta(buffer_handle_t handle) {
    return mGrallocOps->getDynamicHdrMeta(handle);
}

int32_t RTGrallocOps::mapScaleMeta(
        buffer_handle_t handle, metadata_for_rkvdec_scaling_t** metadata) {
    return mGrallocOps->mapScaleMeta(handle, metadata);
}

int32_t RTGrallocOps::unmapScaleMeta(buffer_handle_t handle) {
    return mGrallocOps->unmapScaleMeta(handle);
}

}

