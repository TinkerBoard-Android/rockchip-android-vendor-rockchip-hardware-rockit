/*
 * Copyright (C) 2024 Rockchip Electronics Co. LTD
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
//#ifndef ANDROID_ROCKIT_HW_MPI_H
//#define ANDROID_ROCKIT_HW_MPI_H

#pragma once

#include <aidl/rockchip/hardware/rockit/BnRockitHwMpi.h>
#include <aidl/rockchip/hardware/rockit/Status.h>
#include <cutils/native_handle.h>
#include <utils/Mutex.h>

namespace aidl {
namespace rockchip {
namespace hardware {
namespace rockit {
namespace impl {

using namespace ::android;
using ndk::ScopedAStatus;
#define KEY_NO_VALUES (0)
#define FAILURE(X) X

class RockitHwMpi : public BnRockitHwMpi{
public:
    RockitHwMpi();
    ~RockitHwMpi();

    ScopedAStatus init(const RockitAidlHWParamPairs& pairs, int32_t* _aidl_return) override;
    ScopedAStatus commitBuffer(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) override;
    ScopedAStatus giveBackBuffer(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) override;
    ScopedAStatus process(const RockitAidlHWBufferList& list, int32_t* _aidl_return) override;
    ScopedAStatus enqueue(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) override;
    ScopedAStatus dequeue(RockitAidlHWBuffer* buffer, int32_t* _aidl_return) override;
    ScopedAStatus control(int cmd, const RockitAidlHWParamPairs& param, int32_t* _aidl_return) override;
    ScopedAStatus query(int cmd, RockitAidlHWParamPairs* out, int32_t* _aidl_return) override;
    ScopedAStatus flush(int32_t* _aidl_return) override;
    ScopedAStatus reset(int32_t* _aidl_return) override;
    ScopedAStatus release(int32_t* _aidl_return) override;
    ScopedAStatus toScopedAStatus(const aidl::rockchip::hardware::rockit::Status s) {
    return ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(s));}

protected:
    virtual void* findMppBuffer(int fd);
    virtual void* findDataBuffer(int fd);
    virtual void cleanMppBuffer();
    virtual void cleanMppBuffer(int site);
    virtual void dumpMppBufferList();
    virtual int bufferReady();
    virtual int addDataBufferList(
            int fd, int mapfd, void* data, int size, native_handle_t *handle);
    virtual void freeDataBufferList();
    virtual void freeDataBuffer(int idx);
    virtual uint64_t getValue(const RockitAidlHWParamPairs& pairs, uint32_t key);
    virtual void setValue(RockitAidlHWParamPairs& pairs, uint32_t key, uint64_t value);

private:
    int enableHdrMeta(int enable);
    int enableScaleDec(int enable);

protected:
    void* mCtx;
    void* mInput;
    void* mOutput;
    int   mWidth;
    int   mHeight;
    int   mWStride;
    int   mHStride;
    int   mFormat;
    bool  mDebug;
    Mutex mLock;

private:
    int  mScaleMode;

    struct ScaleThumbInfo {
        int width;
        int height;
        int hstride;
        int vstride;
        int format;
    } mScaleInfo;
};

}  // namespace impl
}  // namespace rockit
}  // namespace hardware
}  // namespace rockchip
}  // namespace aidl

