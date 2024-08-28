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

 //#define LOG_NDEBUG 0
#define LOG_TAG "RockitHwClient"

#include "include/RockitHwClient.h"

#include <utils/Log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <android/binder_manager.h>
#include <cutils/properties.h>

#include <aidl/rockchip/hardware/rockit/IRockitHwMpi.h>
#include <aidl/rockchip/hardware/rockit/BnRockitHwMpi.h>

#include <fcntl.h>
#include <aidlcommonsupport/NativeHandle.h>

#include <aidl/rockchip/hardware/rockit/RockitAidlHWBuffer.h>

using aidl::rockchip::hardware::rockit::RockitAidlHWParamPairs;
using aidl::rockchip::hardware::rockit::IRockitHwMpi;
using aidl::android::hardware::common::NativeHandle;
using aidl::rockchip::hardware::rockit::RockitAidlHWBuffer;

#include <media/Metadata.h>
#include <rockchip/hardware/rockit/hw/1.0/types.h>
#include <rockchip/hardware/rockit/hw/1.0/IRockitHwService.h>
#include <rockchip/hardware/rockit/hw/1.0/IRockitHwInterface.h>

using namespace ::rockchip::hardware::rockit::hw::V1_0;

using namespace std;
using ndk::ScopedAStatus;

namespace android
{

typedef struct _RockitHwCtx {
    std::shared_ptr<IRockitHwMpi> mAidlService;
    sp<IRockitHwInterface> mService;
} RockitHwCtx;

static int status2Int(Status status) {
    switch (status) {
    case Status::OK: {
        return 0;
    }
    default:
        return -1;
    }
}

RockitHwClient::RockitHwClient() {
    RockitHwCtx* ctx = (RockitHwCtx *)malloc(sizeof(RockitHwCtx));
    memset(ctx, 0, sizeof(RockitHwCtx));
    mCtx = (void *)ctx;
    mUseAidl = false;

    // obtain aidl service
    const std::string instance = std::string() + IRockitHwMpi::descriptor + "/default";
    ndk::SpAIBinder  binder = ndk::SpAIBinder(AServiceManager_waitForService(instance.c_str()));
    std::shared_ptr<IRockitHwMpi> rockit = IRockitHwMpi::fromBinder(binder);
    if (rockit != nullptr) {
        ALOGD("%s success to get rockit aidl service", __FUNCTION__);
        ctx->mAidlService = rockit;
        mUseAidl = true;
    } else {
        // obtain hidl service
        sp<IRockitHwService> service = IRockitHwService::getService();
        if (service.get() != NULL) {
            ALOGD("%s success to get rockit hidl service", __FUNCTION__);
            Status fnStatus;
            service->create(
                    [&fnStatus, ctx](
                            Status status, const sp<IRockitHwInterface>& hwInterface) {
                        fnStatus = status;
                        ctx->mService = hwInterface;
                    });
        } else {
            ALOGD("%s fail to get rockit hidl service", __FUNCTION__);
        }
    }
}

RockitHwClient::~RockitHwClient() {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    if (ctx) {
        if (mUseAidl) {
            int ret = -1;
            ctx->mAidlService->release(&ret);
            ctx->mAidlService = NULL;
        } else {
            sp<IRockitHwService> service = IRockitHwService::getService();
            if (service.get() != NULL) {
                service->destroy(ctx->mService);
            }
            if (ctx->mService.get() != NULL)
                ctx->mService.clear();
            ctx->mService = NULL;
        }
        free(ctx);
        ctx = NULL;
    }

    mCtx = NULL;
}

int RockitHwClient::init(int type, void* param) {
    RTHWParamPairs* pairs = (RTHWParamPairs*)param;
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    ALOGI("get type=%d", type);
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        RockitAidlHWParamPairs hw;
        if (pairs != NULL && ctx != NULL && ctx->mAidlService.get() != NULL) {
            AidlRTHWParam2RockitHWParam(hw, pairs);
            int ret = -1;
            if (ctx != nullptr && ctx->mAidlService != nullptr) {
                ctx->mAidlService->init(hw, &ret);
            }
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        RockitHWParamPairs hw;
        if (pairs != NULL && ctx != NULL && ctx->mService.get() != NULL) {
            RTHWParam2RockitHWParam(hw, pairs);
            status = ctx->mService->init((RockitHWType)type, hw);
        }
    }

    return status2Int(status);
}

int RockitHwClient::enqueue(RTHWBuffer& buffer) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        RockitAidlHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            int ret = -1;
            AidlRTBuffer2HwBuffer(buffer, hwBuffer);
            RockitBufferHandle handle(buffer.bufferId, buffer.size);
            hwBuffer.bufferHandle = dupToAidl((native_handle_t*)&handle);
            ctx->mAidlService->enqueue(hwBuffer, &ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        RockitHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mService.get() != NULL) {
            RTBuffer2HwBuffer(buffer, hwBuffer);
            RockitBufferHandle handle(buffer.bufferId, buffer.size);
            hwBuffer.bufferHandle = (native_handle_t*)&handle;
            status = ctx->mService->enqueue(hwBuffer);
        }
    }

    return status2Int(status);
}

int RockitHwClient::dequeue(RTHWBuffer* buffer) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (buffer != NULL) {
        if (mUseAidl) {
            RockitAidlHWBuffer hwBuffer;
            initRTHWBuffer(buffer);
            memset(&hwBuffer, 0, sizeof(hwBuffer));
            if (ctx != NULL && ctx->mAidlService.get() != NULL) {
                int ret = -1;
                ctx->mAidlService->dequeue(&hwBuffer, &ret);
                /*Assign the value from the dequeue to the buffer*/
                if (ret == 0) {
                    status = Status::OK;
                    AidlHwBuffer2RTBuffer(hwBuffer, (RTHWBuffer*)buffer);
                }
            }
        } else {
            RockitHWBuffer hwBuffer;
            initRTHWBuffer(buffer);
            memset(&hwBuffer, 0, sizeof(hwBuffer));
            if (ctx != NULL && ctx->mService.get() != NULL) {
                        ctx->mService->dequeue(
                                [&status, buffer](
                                        Status status1, const RockitHWBuffer& hw) {
                                    status = status1;
                                    if (status == Status::OK) {
                                        HwBuffer2RTBuffer(hw, (RTHWBuffer*)buffer);
                                    }
                                });
            }
        }

    }

    return status2Int(status);
}

int RockitHwClient::commitBuffer(RTHWBuffer& buffer) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        RockitAidlHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            AidlRTBuffer2HwBuffer(buffer, hwBuffer);
            RockitBufferHandle handle(buffer.bufferId, buffer.size);
            int ret = -1;
            hwBuffer.bufferHandle = dupToAidl((native_handle_t*)&handle);
            ctx->mAidlService->commitBuffer(hwBuffer, &ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        RockitHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mService.get() != NULL) {
            RTBuffer2HwBuffer(buffer, hwBuffer);
            RockitBufferHandle handle(buffer.bufferId, buffer.size);
            hwBuffer.bufferHandle = (native_handle_t*)&handle;
            status = ctx->mService->commitBuffer(hwBuffer);
        }
    }

    return status2Int(status);
}

int RockitHwClient::giveBackBuffer(RTHWBuffer& buffer) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    RockitAidlHWBuffer hwBuffer;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        RockitAidlHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            AidlRTBuffer2HwBuffer(buffer, hwBuffer);
            int ret = -1;
            ctx->mAidlService->giveBackBuffer(hwBuffer, &ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        RockitHWBuffer hwBuffer;
        if (ctx != NULL && ctx->mService.get() != NULL) {
            RTBuffer2HwBuffer(buffer, hwBuffer);
            status = ctx->mService->giveBackBuffer(hwBuffer);
        }
    }

    return status2Int(status);
}

int RockitHwClient::process(RockitHWBufferList& list) {
    (void)list;
    return 0;
}

int RockitHwClient::control(uint32_t cmd, void* param) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            int ret = -1;
            RockitAidlHWParamPairs hw;
            RTHWParamPairs* rt = (RTHWParamPairs*)param;
            AidlRTHWParam2RockitHWParam(hw, rt);
            ctx->mAidlService->control(cmd, hw, &ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        if (ctx != NULL && ctx->mService.get() != NULL) {
            RockitHWParamPairs hw;
            RTHWParamPairs* rt = (RTHWParamPairs*)param;
            RTHWParam2RockitHWParam(hw, rt);
            status = ctx->mService->control(cmd, hw);
        }
    }

    return status2Int(status);
}

int RockitHwClient::query(uint32_t cmd, void* param) {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            RockitAidlHWParamPairs hw;
            RTHWParamPairs* rt = (RTHWParamPairs*)param;
            AidlRTHWParam2RockitHWParam(hw, rt);
            int ret = -1;
            ctx->mAidlService->query(cmd, &hw, &ret);
            if (ret == 0) {
                status = Status::OK;
                AidlRockitHWParam2RTHWParam(hw, *rt);
            }
        }
    } else {
        if (ctx != NULL && ctx->mService.get() != NULL) {
            RockitHWParamPairs hw;
            RTHWParamPairs* rt = (RTHWParamPairs*)param;
            RTHWParam2RockitHWParam(hw, rt);
            ctx->mService->query(cmd,
                        [&status, rt](
                                Status status1, const RockitHWParamPairs& hw) {
                            status = status1;
                            if (status == Status::OK) {
                                RockitHWParam2RTHWParam(hw, *rt);
                            }
                        });
            }
    }

    return status2Int(status);
}

int RockitHwClient::flush() {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            int ret = -1;
            ctx->mAidlService->flush(&ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        if (ctx != NULL && ctx->mService.get() != NULL) {
            status = ctx->mService->flush();
        }
    }

    return status2Int(status);
}

int RockitHwClient::reset() {
    RockitHwCtx* ctx = (RockitHwCtx *)mCtx;
    Status status = Status::NO_INIT;

    if (mUseAidl) {
        if (ctx != NULL && ctx->mAidlService.get() != NULL) {
            int ret = -1;
            ctx->mAidlService->reset(&ret);
            if (ret == 0) {
                status = Status::OK;
            }
        }
    } else {
        if (ctx != NULL && ctx->mService.get() != NULL) {
            status = ctx->mService->reset();
        }
    }

    return status2Int(status);
}

void RockitHwClient::initRTHWBuffer(RTHWBuffer* rt) {
    if (rt) {
        rt->bufferId = 0;
        rt->length = 0;
        rt->size = 0;
        rt->pair.counter = 0;
    }
}

/* AIDL type functions include
 * AidlRTBuffer2HwBuffer
 * AidlHwBuffer2RTBuffer
 * AidlRTHWParam2RockitHWParam
 * AidlRockitHWParam2RTHWParam
 */
void RockitHwClient::AidlRTBuffer2HwBuffer(RTHWBuffer& rt, RockitAidlHWBuffer& hw) {
    hw.bufferType = rt.bufferType;
    hw.bufferId = rt.bufferId;
    hw.size = rt.size;
    hw.length = rt.length;

    AidlRTHWParam2RockitHWParam(hw.pair, &rt.pair);
}

void RockitHwClient::AidlHwBuffer2RTBuffer (const RockitAidlHWBuffer& hw, RTHWBuffer* rt) {
    if (rt != NULL) {
        rt->bufferType = hw.bufferType;
        rt->bufferId = hw.bufferId;
        rt->size = hw.size;
        rt->length = hw.length;

        AidlRockitHWParam2RTHWParam(hw.pair, rt->pair);
    }
}

void RockitHwClient::AidlRTHWParam2RockitHWParam(RockitAidlHWParamPairs& hw, RTHWParamPairs* rt) {
    if (rt == NULL) {
        hw.counter = 0;
        hw.pairs.resize(1);
        // set default value
        hw.pairs[0].key = 0xffffffff;
        hw.pairs[0].value = 1;
    } else {
        hw.counter = rt->counter;
        hw.pairs.resize(hw.counter);
        for (int i = 0; i < hw.counter; i++) {
            hw.pairs[i].key = rt->pairs[i].key;
            hw.pairs[i].value = rt->pairs[i].value;
        }
    }
}

void RockitHwClient::AidlRockitHWParam2RTHWParam(const RockitAidlHWParamPairs& hw, RTHWParamPairs& rt) {
    rt.counter = 0;
    if (hw.counter > 0) {
        if(rt.pairs == NULL) {
            rt.pairs = (RTHWParamPair*)malloc(sizeof(RTHWParamPair)*rt.counter);
            ALOGD("RockitHWParam2RTHWParam: malloc buffer, need to free");
        }

        if (rt.pairs != NULL) {
            rt.counter = hw.counter;
            for (int i = 0; i < hw.counter; i++) {
                rt.pairs[i].key = hw.pairs[i].key;
                rt.pairs[i].value = hw.pairs[i].value;
            }
        }
    }
}


/* HIDL type functions include
 * RTBuffer2HwBuffer
 * HwBuffer2RTBuffer
 * RTHWParam2RockitHWParam
 * RockitHWParam2RTHWParam
 */
void RockitHwClient::RTBuffer2HwBuffer(RTHWBuffer& rt, RockitHWBuffer& hw) {
    hw.bufferType = rt.bufferType;
    hw.bufferId = rt.bufferId;
    hw.size = rt.size;
    hw.length = rt.length;

    RTHWParam2RockitHWParam(hw.pair, &rt.pair);
}

void RockitHwClient::HwBuffer2RTBuffer (const RockitHWBuffer& hw, RTHWBuffer* rt) {
    if (rt != NULL) {
        rt->bufferType = hw.bufferType;
        rt->bufferId = hw.bufferId;
        rt->size = hw.size;
        rt->length = hw.length;

        RockitHWParam2RTHWParam(hw.pair, rt->pair);
    }
}

void RockitHwClient::RTHWParam2RockitHWParam(RockitHWParamPairs& hw, RTHWParamPairs* rt) {
    if (rt == NULL) {
        hw.counter = 0;
        hw.pairs.resize(1);
        // set default value
        hw.pairs[0].key = 0xffffffff;
        hw.pairs[0].value = 1;
    } else {
        hw.counter = rt->counter;
        hw.pairs.resize(hw.counter);
        for (int i = 0; i < hw.counter; i++) {
            hw.pairs[i].key = rt->pairs[i].key;
            hw.pairs[i].value = rt->pairs[i].value;
        }
    }
}

void RockitHwClient::RockitHWParam2RTHWParam(const RockitHWParamPairs& hw, RTHWParamPairs& rt) {
    rt.counter = 0;
    if (hw.counter > 0) {
        if(rt.pairs == NULL) {
            rt.pairs = (RTHWParamPair*)malloc(sizeof(RTHWParamPair)*rt.counter);
            ALOGD("RockitHWParam2RTHWParam: malloc buffer, need to free");
        }

        if (rt.pairs != NULL) {
            rt.counter = hw.counter;
            for (int i = 0; i < hw.counter; i++) {
                rt.pairs[i].key = hw.pairs[i].key;
                rt.pairs[i].value = hw.pairs[i].value;
            }
        }
    }
}

}  // namespace android
