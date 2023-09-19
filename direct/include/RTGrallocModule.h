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
 */

#ifndef RT_GRALLOC_MODULE_H
#define RT_GRALLOC_MODULE_H

#include <ui/GraphicBuffer.h>

namespace android {

#ifndef GRALLOC_MODULE_PERFORM_LOCK_RKVDEC_SCALING_METADATA
typedef struct metadata_for_rkvdec_scaling_t
{
    uint64_t version;
    // mask
    uint64_t requestMask;
    uint64_t replyMask;

    // buffer info
    uint32_t width;   // pixel_w
    uint32_t height;  // pixel_h
    uint32_t format;  // drm_fourcc
    uint64_t modifier;// modifier
    uint32_t usage;   // usage
    uint32_t pixel_stride; // pixel_stride

    // image info
    uint32_t srcLeft;
    uint32_t srcTop;
    uint32_t srcRight;
    uint32_t srcBottom;

    // buffer layout
    uint32_t layer_cnt;
    uint32_t fd[4];
    uint32_t offset[4];
    uint32_t byteStride[4];
} metadata_for_rkvdec_scaling_t;
#endif

class RTGrallocModule
{
public:
    static RTGrallocModule* getInstance()
    {
        static RTGrallocModule _gInstance;
        return &_gInstance;
    }

    int setDynamicHdrMeta(buffer_handle_t hnd, int64_t offset);
    int getDynamicHdrMeta(buffer_handle_t hnd, int64_t *offset);
    int mapScaleMeta(buffer_handle_t hnd, metadata_for_rkvdec_scaling_t** metadata);
    int unmapScaleMeta(buffer_handle_t hnd);
    int getHndBufId(buffer_handle_t hnd, uint64_t *buffer_id);
    int getUsage(buffer_handle_t hnd, uint64_t *usage);
    int getSize(buffer_handle_t hnd, int *size);

private:
    RTGrallocModule();
    virtual ~RTGrallocModule();
    const gralloc_module_t *mGralloc;
};

}  // namespace android

#endif // RT_GRALLOC_MODULE_H

