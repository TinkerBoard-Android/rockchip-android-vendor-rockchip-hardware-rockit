/*
 * Copyright (C) 2019 Rockchip Electronics Co. LTD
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

#ifndef ANDROID_ROCKIT_HW_CLIENT_H
#define ANDROID_ROCKIT_HW_CLIENT_H

#include <sys/types.h>

#include <aidl/rockchip/hardware/rockit/RockitAidlHWParamPairs.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWBuffer.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWType.h>

#include "RockitHwDefine.h"

#include <rockchip/hardware/rockit/hw/1.0/types.h>

using aidl::rockchip::hardware::rockit::RockitAidlHWParamPairs;
using aidl::rockchip::hardware::rockit::RockitAidlHWBuffer;
using aidl::rockchip::hardware::rockit::RockitAidlHWType;

using namespace ::rockchip::hardware::rockit::hw::V1_0;

namespace android {

struct RockitHWBufferList {
    uint32_t            size;
    //vec<RockitHWBuffer> bufferList;
    /* add more here if need */
};

class RockitHwClient {
public:
    RockitHwClient();
    virtual ~RockitHwClient();

    virtual int init(int type, void* param);
    virtual int commitBuffer(RTHWBuffer& buffer);
    virtual int giveBackBuffer(RTHWBuffer& buffer);
    virtual int process(RockitHWBufferList& list);
    virtual int enqueue(RTHWBuffer& buffer);
    virtual int dequeue(RTHWBuffer* buffer);
    virtual int control(uint32_t cmd, void* param);
    virtual int query(uint32_t cmd, void* param);
    virtual int flush();
    virtual int reset();

protected:
    static void AidlRTBuffer2HwBuffer(RTHWBuffer& rt, RockitAidlHWBuffer& hw);
    static void AidlHwBuffer2RTBuffer (const RockitAidlHWBuffer& hw, RTHWBuffer* rt);
    static void AidlRTHWParam2RockitHWParam(RockitAidlHWParamPairs& hw, RTHWParamPairs* rt);
    static void AidlRockitHWParam2RTHWParam(const RockitAidlHWParamPairs& hw, RTHWParamPairs& rt);
    virtual void initRTHWBuffer(RTHWBuffer* rt);

    /* Hidl param*/
    static void RTBuffer2HwBuffer(RTHWBuffer& rt, RockitHWBuffer& hw);
    static void HwBuffer2RTBuffer (const RockitHWBuffer& hw, RTHWBuffer* rt);
    static void RTHWParam2RockitHWParam(RockitHWParamPairs& hw, RTHWParamPairs* rt);
    static void RockitHWParam2RTHWParam(const RockitHWParamPairs& hw, RTHWParamPairs& rt);

protected:
    void    *mCtx;
    bool    mUseAidl;

};

}

#endif  //  ANDROID_ROCKIT_HW_CLIENT_H