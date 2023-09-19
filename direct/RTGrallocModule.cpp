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

#include "RTGrallocModule.h"

namespace android {

#define PERFORM_SET_OFFSET_OF_DYNAMIC_HDR_METADATA           0x08100017
#define PERFORM_GET_OFFSET_OF_DYNAMIC_HDR_METADATA           0x08100018
#define PERFORM_LOCK_RKVDEC_SCALING_METADATA                 0x08100019
#define PERFORM_UNLOCK_RKVDEC_SCALING_METADATA               0x0810001A
#define PERFORM_GET_BUFFER_ID                                0x0810001B
#define PERFORM_GET_USAGE                                    0x0feeff03
#define PERFORM_GET_SIZE                                     0x08100012

RTGrallocModule::RTGrallocModule()
{
    mGralloc = NULL;
    int ret = hw_get_module(GRALLOC_HARDWARE_MODULE_ID, (const hw_module_t **)&mGralloc);
    if (ret)
        ALOGE("hw_get_module fail");
}

RTGrallocModule::~RTGrallocModule()
{
}

int RTGrallocModule::setDynamicHdrMeta(buffer_handle_t hnd, int64_t offset)
{
    int ret = 0;
    int op = PERFORM_SET_OFFSET_OF_DYNAMIC_HDR_METADATA;


    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, offset);
    } else {
        ret = -EINVAL;
    }

    if (ret != 0) {
        ALOGE("%s:cann't set dynamic hdr metadata from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::getDynamicHdrMeta(buffer_handle_t hnd, int64_t *offset)
{
    int ret = 0;
    int op = PERFORM_GET_OFFSET_OF_DYNAMIC_HDR_METADATA;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, offset);
    } else {
        ret = -EINVAL;
    }

    if(ret != 0) {
        ALOGE("%s:cann't get dynamic hdr metadata from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::mapScaleMeta(buffer_handle_t hnd, metadata_for_rkvdec_scaling_t** metadata)
{
    int ret = 0;
    int op = PERFORM_LOCK_RKVDEC_SCALING_METADATA;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, metadata);
    } else {
        ret = -EINVAL;
    }

    if (ret != 0) {
        ALOGE("%s:cann't lock rkdevc_scaling_metadata from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::unmapScaleMeta(buffer_handle_t hnd)
{
    int ret = 0;
    int op = PERFORM_UNLOCK_RKVDEC_SCALING_METADATA;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd);
    } else {
        ret = -EINVAL;
    }

    if (ret != 0) {
        ALOGE("%s:cann't unlock rkdevc_scaling_metadata from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::getHndBufId(buffer_handle_t hnd, uint64_t *buffer_id)
{
    int ret = 0;
    int op = PERFORM_GET_BUFFER_ID;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, buffer_id);
    } else {
        ret = -EINVAL;
    }

    if (ret != 0) {
        ALOGE("%s:cann't get buf id from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::getUsage(buffer_handle_t hnd, uint64_t *usage) {
    int ret = 0;
    int op = PERFORM_GET_USAGE;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, usage);
    } else {
        ret = -EINVAL;
    }

    if(ret != 0) {
        ALOGE("%s:cann't get usage from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

int RTGrallocModule::getSize(buffer_handle_t hnd, int *size) {
    int ret = 0;
    int op = PERFORM_GET_SIZE;

    if (mGralloc && mGralloc->perform) {
        ret = mGralloc->perform(mGralloc, op, hnd, size);
    } else {
        ret = -EINVAL;
    }

    if(ret != 0) {
        ALOGE("%s:cann't get size from gralloc", __FUNCTION__);
        goto exit;
    }

exit:
    return ret;
}

}

