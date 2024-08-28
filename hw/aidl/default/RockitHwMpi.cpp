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

 //#define LOG_NDEBUG 0
#define LOG_TAG "RockitHwMpi"

#include <dlfcn.h>
#include <utils/Log.h>
#include "RockitHwMpi.h"
#include "../../hidl/1.0/utils/include/mpp/rk_mpi.h"
#include <sys/mman.h>
#include <utils/Vector.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWCtrCmd.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWDataType.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWParamKey.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWParamPair.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWParamPairs.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWBufferFlags.h>
#include <aidl/rockchip/hardware/rockit/RockitAidlHWQueryCmd.h>
#include <aidlcommonsupport/NativeHandle.h>


using ndk::ScopedAStatus;

using namespace aidl::rockchip::hardware;
using aidl::rockchip::hardware::rockit::RockitAidlHWCtrCmd;
using aidl::rockchip::hardware::rockit::RockitAidlHWParamPair;
using aidl::rockchip::hardware::rockit::RockitAidlHWParamPairs;
using aidl::rockchip::hardware::rockit::RockitAidlHWDataType;
using aidl::rockchip::hardware::rockit::RockitAidlHWParamKey;
using aidl::rockchip::hardware::rockit::RockitAidlHWBufferFlags;
using aidl::rockchip::hardware::rockit::RockitAidlHWQueryCmd;
using aidl::android::hardware::common::NativeHandle;

namespace aidl {
namespace rockchip {
namespace hardware {
namespace rockit {
namespace impl {

enum _MppBufferSite {
    BUFFER_SITE_BY_MPI = 0,
    BUFFER_SITE_BY_ROCKIT = 1,
} MppBufferSite;

#define DATABUFFERMAX 5
#define COMMITBUFFERMAX 50

typedef struct _MppBufferCtx {
    /* this fd is mpp can use, and only using in this process*/
    int mFd;
    /* this fd is can use all process */
    int mUniqueID;
    /* who own this buffer */
    int mSite;
    /* mpp buffer, the fd belong to which mpp buffer */
    MppBuffer mMppBuffer;
    /* native buffer handle */
    native_handle_t *mHandle;
} MppBufferCtx;

/*native_handle_t* getRawHandle(hardware::common::NativeHandle aidlHandle) {
    return (native_handle_t*)(buffer_handle_t)aidlHandle;
}*/

bool importGraphicBuffer(native_handle_t *inHandle, native_handle_t **outHandle) {
    native_handle_t *handle;

    handle = native_handle_clone(inHandle);
    if (handle != NULL) {
        *outHandle = handle;
        return true;
    }

    return false;
}

bool freeGraphicBuffer(native_handle_t *handle) {
    if (handle) {
        native_handle_close(handle);
        native_handle_delete(handle);
    }

    return true;
}

class DataBufferCtx {
public:
    /* this fd is mpp can use, and only using in this process*/
    int mFd;
    /* this fd is can use all process */
    int mUniqueID;
    void *mData;
    int mSize;
    /* who own this buffer */
    int mSite;
    /* native buffer handle */
    native_handle_t *mHandle;

public:
    DataBufferCtx();
    ~DataBufferCtx();
};

typedef struct _MpiCodecContext {
    MppCtx              mpp_ctx;
    MppApi             *mpp_mpi;
    MppBufferGroup      frm_grp;
    /*
     * commit buffer list.
     * This buffers are alloced by rockits,
     * commit to decoder(encoder) for keep frames(stream).
     */
    Vector<MppBufferCtx*>* mCommitList;

    /*
     * commit buffer list.
     * This buffers are alloced by rockits,
     * commit to decoder(encoder) for keep frames(stream).
     */
    Vector<DataBufferCtx*>* mDataList;
} MpiCodecContext;

DataBufferCtx::DataBufferCtx() {
    mFd = -1;
    mUniqueID = -1;
    mData = NULL;
    mSize = 0;
    mSite = BUFFER_SITE_BY_MPI;
}

DataBufferCtx::~DataBufferCtx() {
    if (mData != NULL) {
        munmap(mData, mSize);
        mData = NULL;
    }
    if (mHandle != NULL) {
        freeGraphicBuffer(mHandle);
    }
    mSize = 0;
}

uint64_t RockitHwMpi::getValue(const RockitAidlHWParamPairs& param, uint32_t key) {
    uint64_t  value = (uint64_t)KEY_NO_VALUES;
    for (int i = 0; i < param.counter; i ++) {
        if (param.pairs[i].key == key) {
            value = param.pairs[i].value;
            break;
        }
    }

    return value;
}

void RockitHwMpi::setValue(RockitAidlHWParamPairs& param, uint32_t key, uint64_t value) {
    int size = param.counter;
    param.counter ++;
    param.pairs[size].key = key;
    param.pairs[size].value = value;
}


/*
 * Des: using mUniqueID to find the mpp buffer
 *       this function is used to give back buffer to mpi,
 * Param: fd : the unique ID.
 * Return: the index of mpp buffer in MppBufferList
 */
void* RockitHwMpi::findMppBuffer(int fd) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    MppBufferCtx* buffer = NULL;
    if (ctx != NULL && ctx->mCommitList != NULL) {
        for (int i = 0; i < ctx->mCommitList->size(); i++) {
            buffer = ctx->mCommitList->editItemAt(i);
            if (buffer && buffer->mUniqueID == fd) {
                return (void*)buffer;
            }
        }
    }

    return NULL;
}

/*
 * only clean buffer which owner by mpi/mpp
 */
void RockitHwMpi::cleanMppBuffer() {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx != NULL) {
        while (ctx->mCommitList != NULL && !ctx->mCommitList->isEmpty()) {
            MppBufferCtx* buffer = ctx->mCommitList->editItemAt(0);
            if (buffer != NULL) {
                if (buffer->mSite == BUFFER_SITE_BY_ROCKIT) {
                    if (buffer->mMppBuffer != NULL) {
                        mpp_buffer_put(buffer->mMppBuffer);
                    }
                }

                if (buffer->mHandle != NULL) {
                    freeGraphicBuffer(buffer->mHandle);
                }
                delete buffer;
            }

            ctx->mCommitList->removeAt(0);
        }
    }
}

void RockitHwMpi::cleanMppBuffer(int site) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    dumpMppBufferList();
    if (ctx != NULL && ctx->mCommitList != NULL) {
        for (int i = ctx->mCommitList->size()-1; i >= 0; i--) {
            MppBufferCtx* buffer = ctx->mCommitList->editItemAt(i);
            if (buffer != NULL && buffer->mSite == site) {
                if (buffer->mHandle != NULL) {
                    freeGraphicBuffer(buffer->mHandle);
                }
                delete buffer;
                ctx->mCommitList->removeAt(i);
            }
        }

        if (mDebug) {
            for (int i = 0; i < ctx->mCommitList->size(); i++) {
                MppBufferCtx* buffer = ctx->mCommitList->editItemAt(i);
                if (buffer != NULL ) {
                     ALOGD("%s: left i = %d, mUniqueID = %d, fd = %d",
                        __FUNCTION__, i, buffer->mUniqueID, buffer->mFd);
                }
            }
        }
    }
}

void* RockitHwMpi::findDataBuffer(int fd) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx != NULL) {
        DataBufferCtx* buffer = NULL;
        for (int i = 0; i < ctx->mDataList->size(); i++) {
            buffer = ctx->mDataList->editItemAt(0);
            if (buffer && buffer->mUniqueID == fd) {
                return (void*)buffer;
            }
        }
    }

    return NULL;
}

int RockitHwMpi::addDataBufferList(
        int uniquefd, int mapfd,void* data, int size, native_handle_t *handle) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx != NULL && ctx->mDataList != NULL) {
        if (ctx->mDataList->size() >= DATABUFFERMAX) {
            ALOGD("%s: mDataList is full, size = %d", __FUNCTION__, (int)ctx->mDataList->size());
        }

        ALOGD("%s: mUniqueID = %d, mapfd = %d, data = %p", __FUNCTION__, uniquefd, mapfd, data);
        DataBufferCtx* buffer = new DataBufferCtx();
        assert(buffer != NULL);
        buffer->mFd = mapfd;
        buffer->mUniqueID = uniquefd;
        buffer->mData = data;
        buffer->mSize = size;
        buffer->mHandle = handle;
        buffer->mSite = BUFFER_SITE_BY_MPI;
        ctx->mDataList->push(buffer);
        return 0;
    }

    return -1;
}

void RockitHwMpi::freeDataBuffer(int bufferId) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    ALOGD("%s: size = %d, bufferId = %d", __FUNCTION__, (int)ctx->mDataList->size(), bufferId);
    if (ctx != NULL && ctx->mDataList != NULL) {
        for (int i = 0; i < ctx->mDataList->size(); i++){
            DataBufferCtx* buffer = ctx->mDataList->editItemAt(i);
            if (buffer && buffer->mUniqueID == bufferId) {
                ctx->mDataList->removeAt(i);
                delete buffer;
                return;
            }
        }
    }
}

void RockitHwMpi::freeDataBufferList() {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx != NULL) {
        while (ctx->mDataList != NULL && !ctx->mDataList->isEmpty()) {
            DataBufferCtx* buffer = ctx->mDataList->editItemAt(0);
            if (buffer) {
                delete buffer;
            }
            ctx->mDataList->removeAt(0);
        }
    }
}

void RockitHwMpi::dumpMppBufferList() {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx != NULL && ctx->mCommitList != NULL) {
        for (int i = 0; i < ctx->mCommitList->size(); i++) {
            MppBufferCtx* buffer = ctx->mCommitList->editItemAt(i);
            if (buffer != NULL)
                ALOGD("%s this = %p, i = %d, map fd = %d, mUniqueID = %d, mMppBuffer = %p, mSite = %d",
                    __FUNCTION__, this, i, buffer->mFd, buffer->mUniqueID,
                    buffer->mMppBuffer, buffer->mSite);
        }
    }
}


RockitHwMpi::RockitHwMpi() {
    ALOGD("%s %p", __FUNCTION__, this);
    mCtx = NULL;
    mInput = NULL;
    mOutput = NULL;
    mDebug = false;
    mWidth = 0;
    mHeight = 0;
    mWStride = 0;
    mHStride = 0;
    mFormat = 0;
    mScaleMode = 0;
}

RockitHwMpi::~RockitHwMpi() {
    ALOGD("%s %p", __FUNCTION__, this);
    if (mCtx != NULL) {
        reset(0);
        freeDataBufferList();
        cleanMppBuffer();
        MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
        if (ctx->frm_grp != NULL) {
            mpp_buffer_group_put(ctx->frm_grp);
            ctx->frm_grp = NULL;
        }

        if (ctx->mpp_ctx != NULL) {
            mpp_destroy(ctx->mpp_ctx);
            ctx->mpp_ctx = NULL;
        }

        if (ctx->mDataList != NULL) {
            delete ctx->mDataList;
            ctx->mDataList = NULL;
        }
        if (ctx->mCommitList != NULL) {
            delete ctx->mCommitList;
            ctx->mCommitList = NULL;
        }

        free(ctx);
        mCtx = NULL;
    }
}

ScopedAStatus RockitHwMpi::init(const RockitAidlHWParamPairs& pairs, int32_t* _aidl_return) {
    MPP_RET             err     = MPP_OK;
    MppCtx              mpp_ctx = NULL;
    MppApi             *mpp_mpi = NULL;
    MppBufferGroup      frm_grp = NULL;
    MppCodingType       mpp_coding_type;
    uint32_t            param   = 1;

    uint32_t            type = 0;
    uint32_t            width = 0;
    uint32_t            height = 0;
    uint32_t            format = 0;
    uint32_t            fastMode = 0;
    uint32_t            fbcOutput = 0;
    uint32_t            timeMode = 0;
    uint32_t            hdrMetaEn = 0;
    uint32_t            scaleMode = 0;
    uint32_t            debug = 0;
    uint32_t            enable_fast_play = 2; // 0: disable, 1: enable, 2: enable_once

    Mutex::Autolock autoLock(mLock);
    MpiCodecContext* ctx = (MpiCodecContext*)malloc(sizeof(MpiCodecContext));
    if (ctx == NULL) {
        ALOGD("%s:%d malloc fail", __FUNCTION__, __LINE__);
        goto FAIL;
    }

    memset(ctx, 0, sizeof(*ctx));

    err = mpp_create(&mpp_ctx, &mpp_mpi);
    if (err != MPP_OK) {
        ALOGD("%s:%d create fail", __FUNCTION__, __LINE__);
        goto FAIL;
    }

    // get parameters from metadata
    type   = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_CODECID);
    width  = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH);
    height = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT);
    format = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_FORMAT);
    fastMode = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_FASTMODE);
    fbcOutput = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_FBC_OUTPUT);
    timeMode = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_PRESENT_TIME_ORDER);
    hdrMetaEn = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_HDR_META_EN);
    scaleMode = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_SCALE_EN);

    debug  = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_DEBUG);

    if (debug > 0) {
        mDebug = true;
        ALOGD("%s: type = %d, width = %d, height = %d, format = %d,fastMode = %d, timeMode = %d",
            __FUNCTION__, type, width, height, format, fastMode, timeMode);
    }

    if ((type <= 0) || (width <= 0) || (height <= 0)) {
        ALOGE("%s: type = 0x%x, width = %d, height = %d, format = 0x%x not support",
            __FUNCTION__, type, width, height, format);
        goto FAIL;
    }

    mpp_coding_type = (MppCodingType)type;
    if (mpp_coding_type == MPP_VIDEO_CodingUnused) {
        ALOGE("%s unsupport rockit codec id: 0x%x", __FUNCTION__, type);
        goto FAIL;
    }

    if (width <= 0 || height <= 0) {
        goto FAIL;
    }

    if (fastMode > 0) {
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_PARSER_FAST_MODE, &param);
    }

    err = mpp_init(mpp_ctx, MPP_CTX_DEC, mpp_coding_type);
    if (err != MPP_OK) {
        ALOGE("%s unsupport rockit codec id: 0x%x", __FUNCTION__, type);
        goto FAIL;
    }

    {
        MppFrame frame = NULL;

        uint32_t mppFormat = format;

        if (fbcOutput) {
            ALOGD("use mpp fbc output mode");
            mppFormat |= MPP_FRAME_FBC_AFBC_V2;
        }
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_OUTPUT_FORMAT, (MppParam)&mppFormat);

        mpp_frame_init(&frame);
        mpp_frame_set_width(frame, width);
        mpp_frame_set_height(frame, height);
        mpp_frame_set_fmt(frame, (MppFrameFormat)mppFormat);
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_FRAME_INFO, (MppParam)frame);

        /*
         * in old mpp version, MPP_DEC_SET_FRAME_INFO can't provide
         * stride information, so it can only use unaligned width
         * and height. Infochange is used to solve this problem.
         */
        if (mpp_frame_get_hor_stride(frame) <= 0
                || mpp_frame_get_ver_stride(frame) <= 0) {
            mpp_frame_set_hor_stride(frame, width);
            mpp_frame_set_ver_stride(frame, height);
            mpp_mpi->control(mpp_ctx, MPP_DEC_SET_FRAME_INFO, (MppParam)frame);
        }

        mWidth = width;
        mHeight = height;
        mWStride = mpp_frame_get_hor_stride(frame);
        mHStride = mpp_frame_get_ver_stride(frame);
        mFormat = mppFormat;

        mpp_frame_deinit(&frame);
    }

    if (timeMode > 0) {
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_PRESENT_TIME_ORDER, &param);
    }

    // init frame grp
    err = mpp_buffer_group_get_external(&frm_grp, MPP_BUFFER_TYPE_ION);
    if (err != MPP_OK) {
        ALOGE("%s unsupport rockit codec id: 0x%x", __FUNCTION__, type);
        goto FAIL;
    }

    // TODO(control cmds)
    mpp_mpi->control(mpp_ctx, MPP_DEC_SET_EXT_BUF_GROUP, frm_grp);
    mpp_mpi->control(mpp_ctx, MPP_DEC_SET_ENABLE_FAST_PLAY, &enable_fast_play);

    ctx->mpp_ctx = mpp_ctx;
    ctx->mpp_mpi = mpp_mpi;
    ctx->frm_grp = frm_grp;
    mCtx = (void*)ctx;

    if (hdrMetaEn) {
        ALOGD("enable hdr meta");
        enableHdrMeta(1);
    }
    if (scaleMode) {
        enableScaleDec(scaleMode);
    }

    mpp_buffer_group_clear(ctx->frm_grp);

    ctx->mCommitList = new Vector<MppBufferCtx*>;
    ctx->mDataList = new Vector<DataBufferCtx*>;
    assert(ctx->mCommitList != NULL);
    assert(ctx->mDataList != NULL);

    *_aidl_return = 0;
    return ScopedAStatus::ok();

FAIL:
    if (mpp_ctx) {
        mpp_destroy(mpp_ctx);
        mpp_ctx =NULL;
    }
    if (ctx) {
        free(ctx);
        ctx = NULL;
    }

    mCtx = NULL;
    return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
}

ScopedAStatus RockitHwMpi::enqueue(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    if (mCtx == NULL) {
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }

    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    int      ret         = 0;

    // mpp data structures
    MPP_RET     err         = MPP_OK;
    MppPacket   pkt         = NULL;
    MppCtx      mpp_ctx     = ctx->mpp_ctx;
    MppApi     *mpp_mpi     = ctx->mpp_mpi;
    uint32_t    eos         = 0;
    uint32_t    extradata   = 0;
    uint32_t    flags       = 0;
    uint64_t    pts         = 0ll;
    uint64_t    dts         = 0ll;
    int         fd          = -1;
    void*       data        = NULL;
    const RockitAidlHWParamPairs& pairs = buffer.pair;
    uint32_t    size        = buffer.size;
    uint32_t    length      = buffer.length;


    flags  = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_FLAGS);
    pts = getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_PTS);
    dts = getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_DTS);

    eos = (flags & (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_EOS);
    extradata = (flags & (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_EXTRA_DATAS);
  //  newbuffer = (flags & (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_NEW_HW_BUFFER);

    if (!eos) {
        DataBufferCtx* bufferCtx = (DataBufferCtx*)findDataBuffer((int)buffer.bufferId);
        if (bufferCtx == NULL) {
            native_handle_t *handle;
            void *tmpPtr = NULL;
            native_handle_t* to = dupFromAidl(buffer.bufferHandle);

            if (!importGraphicBuffer(to, &handle)) {
                ALOGE("failed to import input buffer");
                ret = -1;
                goto EXIT;
            }

            fd = handle->data[0];
            size = buffer.size;

            tmpPtr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (tmpPtr == NULL) {
                ALOGE("failed to mmap input buffer");
                ret = -1;
                goto EXIT;
            }

            data = tmpPtr;

            ret = addDataBufferList(buffer.bufferId, fd, data, size, handle);
            if (ret < 0) {
                ALOGE("failed to addDataBufferList");
                ret = -1;
                goto EXIT;
            }
            native_handle_close(to);
            native_handle_delete(to);
        } else {
            data = bufferCtx->mData;
        }
    } else {
        data = NULL;
        length = 0;
    }

    mpp_packet_init(&pkt, data, length);
    if (mDebug) {
        ALOGD("%s: fd = %d, map fd = %d, length = %d,data = %p, pts = %lld, dts = %lld, eos = %d, extradata = %d",
            __FUNCTION__, (int)buffer.bufferId, fd, length, data, (long long)pts, (long long)dts, eos, extradata);
    }

    if (eos > 0) {
        mpp_packet_set_eos(pkt);
    }

    mpp_packet_set_pts(pkt, pts);
    mpp_packet_set_dts(pkt, dts);

    if (extradata > 0) {
        mpp_packet_set_extra_data(pkt);
    }

    mpp_packet_set_pos(pkt, data);
    mpp_packet_set_length(pkt, length);

    err = mpp_mpi->decode_put_packet(mpp_ctx, pkt);
    if (MPP_OK != err) {
        ALOGE("decode put packet fail");
        ret = -1;
    }

EXIT:
    if (pkt != NULL) {
        mpp_packet_deinit(&pkt);
    }
    if (!ret) {
        *_aidl_return = 0;
        return ScopedAStatus::ok();
    } else {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
}

ScopedAStatus RockitHwMpi::dequeue(RockitAidlHWBuffer* hwBuffer, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx == NULL) {
        ALOGE("%s ctx = NULL", __FUNCTION__);
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }

    MppFrame                mpp_frame = NULL;
    MPP_RET                 err = MPP_OK;
    MppCtx                  mpp_ctx = NULL;
    MppApi                 *mpp_mpi = NULL;
    MppBufferGroup          frm_grp;
    MppBuffer               buffer = NULL;
    RockitAidlHWParamPairs     &param = hwBuffer->pair;
    RK_S32                  hdrMetaOffset = 0;
    RK_S32                  hdrMetaSize = 0;
    RK_S32                  scaleYOffset = 0;
    RK_S32                  scaleUvOffset = 0;
    bool isI4O2 = false;
    int  eos = 0;
    int  ret = 0;
    int  infochange = 0;
    uint64_t flags = 0;
    int  fd = 0;
    hwBuffer->bufferId = 0;
    param.pairs.resize(20);
    param.counter = 0;

    mpp_ctx = ctx->mpp_ctx;
    mpp_mpi = ctx->mpp_mpi;
    frm_grp = ctx->frm_grp;

    err = mpp_mpi->decode_get_frame(mpp_ctx, &mpp_frame);
    if (MPP_OK != err) {
        ret = -1;
        goto __FAILED;
    }

    if (mpp_frame) {
        MppBufferInfo info;
        if (mpp_frame_get_info_change(mpp_frame)) {
            RK_U32 width = mpp_frame_get_width(mpp_frame);
            RK_U32 height = mpp_frame_get_height(mpp_frame);
            RK_U32 hor_stride = mpp_frame_get_hor_stride(mpp_frame);
            RK_U32 ver_stride = mpp_frame_get_ver_stride(mpp_frame);

            ALOGD("decode_get_frame get info changed found\n");
            ALOGD("decoder require buffer w:h [%d:%d] stride [%d:%d]",
                        width, height, hor_stride, ver_stride);
        } else {
            buffer = mpp_frame_get_buffer(mpp_frame);
        }

        // get media buffer from mpp buffer
        infochange = mpp_frame_get_info_change(mpp_frame);
        eos = mpp_frame_get_eos(mpp_frame);
        if (buffer) {
            mpp_buffer_info_get(buffer, &info);
            hwBuffer->bufferId = info.index;
            {
                MppBufferCtx* bufferCtx = (MppBufferCtx*)findMppBuffer(hwBuffer->bufferId);
                if (bufferCtx != NULL) {
                    bufferCtx->mSite = BUFFER_SITE_BY_ROCKIT;
                    fd = bufferCtx->mFd;
                } else {
                    ALOGW("%s can't find mpp buffer by bufferId %d, ignore it",
                            __FUNCTION__, hwBuffer->bufferId);
                    ret = -1;
                    goto __FAILED;
                }
            }
        } else if (infochange || eos) {
            // info change or eos will reciver a empty buffer
            hwBuffer->length = 0;
            hwBuffer->bufferId = -1;
        } else {
            ret = -1;
            goto __FAILED;
        }

        isI4O2 = (mpp_frame_get_mode(mpp_frame) & MPP_FRAME_FLAG_IEP_DEI_MASK) == MPP_FRAME_FLAG_IEP_DEI_I4O2;
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH_STRIDE,
            (uint64_t)mpp_frame_get_hor_stride(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT_STRIDE,
            (uint64_t)mpp_frame_get_ver_stride(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH,
            (uint64_t)mpp_frame_get_width(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT,
            (uint64_t)mpp_frame_get_height(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_PTS,
            (uint64_t)mpp_frame_get_pts(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_DTS,
            (uint64_t)mpp_frame_get_dts(mpp_frame));
        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_FORMAT,
            (uint64_t)mpp_frame_get_fmt(mpp_frame));

        if (mpp_frame_has_meta(mpp_frame) && MPP_FRAME_FMT_IS_HDR(mpp_frame_get_fmt(mpp_frame))) {
            MppMeta meta = mpp_frame_get_meta(mpp_frame);

            mpp_meta_get_s32(meta, KEY_HDR_META_OFFSET, &hdrMetaOffset);
            mpp_meta_get_s32(meta, KEY_HDR_META_SIZE, &hdrMetaSize);
            if (hdrMetaOffset && hdrMetaSize) {
                setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_HDR_META_OFFSET,
                         (uint64_t)hdrMetaOffset);
                setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_HDR_META_SIZE,
                         (uint64_t)hdrMetaSize);
            }
        }

        if (mScaleMode && mpp_frame_has_meta(mpp_frame) && mpp_frame_get_thumbnail_en(mpp_frame)) {
            MppMeta meta = NULL;

            meta = mpp_frame_get_meta(mpp_frame);
            mpp_meta_get_s32(meta, KEY_DEC_TBN_Y_OFFSET, &scaleYOffset);
            mpp_meta_get_s32(meta, KEY_DEC_TBN_UV_OFFSET, &scaleUvOffset);
            if (scaleYOffset && scaleUvOffset) {
                setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_SCALE_Y_OFFSET,
                         (uint64_t)scaleYOffset);
                setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_SCALE_UV_OFFSET,
                         (uint64_t)scaleUvOffset);
            }
        }

        if (mpp_frame_get_errinfo(mpp_frame) || mpp_frame_get_discard(mpp_frame)) {
            flags |= (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_ERROR_INFOR;
        }
        if (isI4O2) {
            flags |= (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_I4O2;
        }

        if (infochange) {
            flags |= (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_INFOR_CHANGE;
        } else if (eos) {
            flags |= (uint32_t)RockitAidlHWBufferFlags::HW_FLAGS_EOS;
        }

        setValue(param, (uint32_t)RockitAidlHWParamKey::HW_KEY_FLAGS, flags);
        if (infochange || eos) {
        //    hwBuffer.length = 0;
        //    hwBuffer.bufferId = -1;
        } else {
            hwBuffer->length = mpp_frame_get_hor_stride(mpp_frame) * mpp_frame_get_ver_stride(mpp_frame) * 3 / 2;
        }

        if (mDebug) {
           ALOGE("%s: this = %p, mUniqueID = %d, fd = %d, mppBuffer = %p, mpp_frame = %p,frame width: %d frame height: %d width: %d height %d "
                                  "pts %lld dts %lld hdrMetaOffset %d thumbYOffset %d, thumbUvOffset %d "
                                  "Err %d EOS %d Infochange %d isI4O2: %d flags: %lld",
                                  __FUNCTION__, this, hwBuffer->bufferId,
                                  fd, buffer, mpp_frame,
                                  mpp_frame_get_hor_stride(mpp_frame),
                                  mpp_frame_get_ver_stride(mpp_frame),
                                  mpp_frame_get_width(mpp_frame),
                                  mpp_frame_get_height(mpp_frame),
                                  mpp_frame_get_pts(mpp_frame),
                                  mpp_frame_get_dts(mpp_frame),
                                  hdrMetaOffset, scaleYOffset, scaleUvOffset,
                                  mpp_frame_get_errinfo(mpp_frame),
                                  eos, infochange, isI4O2,
                                  (long long)flags);
        }
    } else {
        ret = -1;
    }
    if (buffer)
        mpp_buffer_inc_ref(buffer);

__FAILED:
    if (mpp_frame) {
        mpp_frame_deinit(&mpp_frame);
        mpp_frame = NULL;
    }

    if (!ret) {
        *_aidl_return = 0;
        return ScopedAStatus::ok();
    } else {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
}

ScopedAStatus RockitHwMpi::commitBuffer(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx == NULL) {
        ALOGE("%s ctx = NULL", __FUNCTION__);
        *_aidl_return = -1;
        return toScopedAStatus(Status::INTERNAL_ERROR);
    }

    int ret = 0;
    MppBufferInfo info;
    MppBuffer mppBuffer = NULL;
    MppBufferCtx* bufferCtx = NULL;
    native_handle_t *handle;

    native_handle_t* to = dupFromAidl(buffer.bufferHandle);

    if (!importGraphicBuffer(to, &handle)) {
        ALOGE("failed to import output buffer");
        ret = -1;
        goto __FAILED;
    }

    memset(&info, 0, sizeof(MppBufferInfo));

    info.type = MPP_BUFFER_TYPE_ION;
    info.fd = handle->data[0];
    info.ptr = NULL;
    info.hnd = NULL;
    info.size = buffer.size;
    info.index = buffer.bufferId;

    mpp_buffer_import_with_tag(ctx->frm_grp, &info, &mppBuffer, "Rockit-Mpp-Group", __FUNCTION__);
    if (1) {
        ALOGE("%s: this = %p, fd = %d, mUniqueID = %d, size = %d, mppBuffer = %p",
            __FUNCTION__, this, info.fd, buffer.bufferId, (int)info.size, mppBuffer);
    }

    bufferCtx = (MppBufferCtx*)findMppBuffer(buffer.bufferId);
    if (bufferCtx == NULL) {
        bufferCtx = new MppBufferCtx();
        bufferCtx->mFd = info.fd;
        bufferCtx->mUniqueID = buffer.bufferId;
        bufferCtx->mMppBuffer = mppBuffer;
        bufferCtx->mSite = BUFFER_SITE_BY_MPI;
        bufferCtx->mHandle = handle;
        ctx->mCommitList->push(bufferCtx);

        if (ctx->mCommitList->size() >= COMMITBUFFERMAX) {
            ALOGE("%s:%d too many buffer in list", __FUNCTION__, __LINE__);
            dumpMppBufferList();
        }
    } else {
        ALOGE("%s:%d add buffer fail, already in it", __FUNCTION__, __LINE__);
        if (mDebug) {
            dumpMppBufferList();
        }
    }

__FAILED:
    native_handle_close(to);
    native_handle_delete(to);
    if (!ret) {
        *_aidl_return = 0;
        return ScopedAStatus::ok();
    } else {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
}

ScopedAStatus RockitHwMpi::giveBackBuffer(const RockitAidlHWBuffer& buffer, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    if (ctx == NULL) {
        return toScopedAStatus(Status::INTERNAL_ERROR);
    }

    int fd = buffer.bufferId;

    MppBufferCtx* bufferCtx = (MppBufferCtx*)findMppBuffer(fd);
    if (bufferCtx != NULL) {
        MppBuffer mppBuffer = bufferCtx->mMppBuffer;
        bufferCtx->mSite = BUFFER_SITE_BY_MPI;
        if (mDebug) {
            ALOGE("%s this = %p, mUniqueID = %d, mFd = %d, mppBuffer = %p",
                __FUNCTION__, this, fd, bufferCtx->mFd, mppBuffer);
        }
        if (mppBuffer != NULL) {
            mpp_buffer_put(mppBuffer);
        } else {
             ALOGE("%s mppBuffer = NULL, fd = %d", __FUNCTION__, fd);
        }
    } else {
        ALOGE("%s: no find buffer in list, fd = %d", __FUNCTION__, fd);
        if (mDebug) {
            dumpMppBufferList();
        }
    }

    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus RockitHwMpi::process(const RockitAidlHWBufferList& list, int32_t* _aidl_return) {
    (void)list;
    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus RockitHwMpi::reset(int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    if (mCtx == NULL) {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }

    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    int ret = ctx->mpp_mpi->reset(ctx->mpp_ctx);
    if (MPP_OK != ret) {
        ALOGE("reset: mpi->reset failed\n");
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus RockitHwMpi::flush(int32_t* _aidl_return) {
    if (mCtx == NULL) {
        *_aidl_return = -1;
        return toScopedAStatus(Status::INTERNAL_ERROR);
    }

    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    int ret = ctx->mpp_mpi->reset(ctx->mpp_ctx);
    if (MPP_OK != ret) {
        ALOGE("flush: mpi->reset failed\n");
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }

    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus RockitHwMpi::release(int32_t* _aidl_return) {
    ALOGD("%s %p", __FUNCTION__, this);
    int ret = -1;
    if (mCtx != NULL) {
        reset(&ret);
        freeDataBufferList();
        cleanMppBuffer();
        MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
        if (ctx->frm_grp != NULL) {
            mpp_buffer_group_put(ctx->frm_grp);
            ctx->frm_grp = NULL;
        }

        if (ctx->mpp_ctx != NULL) {
            mpp_destroy(ctx->mpp_ctx);
            ctx->mpp_ctx = NULL;
        }

        if (ctx->mDataList != NULL) {
            delete ctx->mDataList;
            ctx->mDataList = NULL;
        }
        if (ctx->mCommitList != NULL) {
            delete ctx->mCommitList;
            ctx->mCommitList = NULL;
        }

        free(ctx);
        mCtx = NULL;
    }
    *_aidl_return = 0;
    return ScopedAStatus::ok();
}

ScopedAStatus RockitHwMpi::control(int cmd, const RockitAidlHWParamPairs& param, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    int ret = 0;
    if (mCtx == NULL) {
        *_aidl_return = -1;
        return toScopedAStatus(Status::INTERNAL_ERROR);
    }

    RockitAidlHWParamPairs pairs = (RockitAidlHWParamPairs)param;
    RockitAidlHWCtrCmd event = (RockitAidlHWCtrCmd)cmd;
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    switch (event) {
        case RockitAidlHWCtrCmd::HW_CMD_BUFFER_GROUP_CLEAR:
            if (mDebug) {
                ALOGD("%s: HW_CMD_BUFFER_GROUP_CLEAR", __FUNCTION__);
                dumpMppBufferList();
            }
            freeDataBufferList();
            cleanMppBuffer();
            mpp_buffer_group_clear(ctx->frm_grp);
            break;
        case RockitAidlHWCtrCmd::HW_CMD_BUFFER_READY:
            if (mDebug) {
                ALOGD("%s: HW_CMD_BUFFER_READY", __FUNCTION__);
            }
            ret = bufferReady();
            break;
        case RockitAidlHWCtrCmd::HW_CMD_BUFFER_DATA_CLEAR: {
                if (mDebug) {
                    ALOGD("%s: HW_CMD_BUFFER_DATA_CLEAR", __FUNCTION__);
                }

                int buffer_id = (int)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_DATA_BUFFER);
                freeDataBuffer(buffer_id);
            } break;
        case RockitAidlHWCtrCmd::HW_CMD_SCALE_EN: {
                if (mDebug) {
                    ALOGD("%s: HW_CMD_SCALE_EN", __FUNCTION__);
                }

                int scaleMode = (uint32_t)getValue(pairs, (uint32_t)RockitAidlHWParamKey::HW_KEY_SCALE_EN);
                enableScaleDec(scaleMode);
            } break;

        default:
            ALOGE("%s: cmd = %d not support", __FUNCTION__, cmd);
            ret = -1;
            break;
    }

    if (!ret) {
        *_aidl_return = 0;
        return ScopedAStatus::ok();
    } else {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
}

ScopedAStatus RockitHwMpi::query(int cmd, RockitAidlHWParamPairs* out, int32_t* _aidl_return) {
    Mutex::Autolock autoLock(mLock);
    int result = 0;
    if (mCtx == NULL) {
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }

    RockitAidlHWQueryCmd event = (RockitAidlHWQueryCmd)cmd;
    switch (event) {
        case RockitAidlHWQueryCmd::KEY_HW_QUERY_WIDTH_STRIDE: {
                out->pairs.resize(1);
                out->counter = 0;
                setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH_STRIDE, (uint64_t)mWStride);
            } break;
        case RockitAidlHWQueryCmd::KEY_HW_QUERY_HEIGHT_STRIDE: {
                out->pairs.resize(1);
                out->counter = 0;
                setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT_STRIDE, (uint64_t)mHStride);
            } break;
        case RockitAidlHWQueryCmd::KEY_HW_QUERY_UNUSED_BUFFER_COUNTER: {
                out->pairs.resize(1);
                out->counter = 0;
                int number = 0;
                MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
                if (ctx) {
                    number = mpp_buffer_group_unused(ctx->frm_grp);
                }
                setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_TOKEN, (uint64_t)number);
            } break;
        case RockitAidlHWQueryCmd::KEY_HW_QUERY_BUF_HDL_IPC: {
                out->pairs.resize(1);
                out->counter = 0;
                setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_BUF_HDL_IPC, 1);
            } break;
        case RockitAidlHWQueryCmd::KEY_HW_QUERY_SCALE_THUMB_INFO: {
                if (mScaleMode) {
                    out->pairs.resize(5);
                    out->counter = 0;
                    setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH, mScaleInfo.width);
                    setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT, mScaleInfo.height);
                    setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_WIDTH_STRIDE, mScaleInfo.hstride);
                    setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_HEIGHT_STRIDE, mScaleInfo.vstride);
                    setValue(*out, (uint32_t)RockitAidlHWParamKey::HW_KEY_FORMAT, mScaleInfo.format);
                } else {
                    ALOGE("query thumbnail info but not in scale mode");
                    result = -1;
                }
            } break;
        default:
            ALOGD("%s: cmd = %d not support, add codes here", __FUNCTION__, event);
            result = -1;
            break;
    }
    if (!result) {
        *_aidl_return = 0;
        return ScopedAStatus::ok();
    } else {
        *_aidl_return = -1;
        return toScopedAStatus(FAILURE(Status::INTERNAL_ERROR));
    }
}

int RockitHwMpi::bufferReady() {
    int ret = 0;
    if (mCtx == NULL) {
        return -1;
    }

    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    MppCtx mpp_ctx         = ctx->mpp_ctx;
    MppApi *mpp_mpi        = ctx->mpp_mpi;
    MppBufferGroup frm_grp = ctx->frm_grp;

    if ((mpp_ctx != NULL) && (mpp_ctx != NULL) && (frm_grp != NULL)) {
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_EXT_BUF_GROUP, frm_grp);
        mpp_mpi->control(mpp_ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
    } else {
        ret = -1;
    }

    return ret;
}

int RockitHwMpi::enableHdrMeta(int enable) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    MppCtx mpp_ctx  = ctx->mpp_ctx;
    MppApi *mpp_mpi = ctx->mpp_mpi;

    if (mpp_ctx == NULL || mpp_mpi == NULL)
        return -1;

    MppDecCfg cfg;
    mpp_dec_cfg_init(&cfg);

    mpp_mpi->control(mpp_ctx, MPP_DEC_GET_CFG, cfg);
    mpp_dec_cfg_set_u32(cfg, "base:enable_hdr_meta", enable);
    mpp_mpi->control(mpp_ctx, MPP_DEC_SET_CFG, cfg);
    mpp_dec_cfg_deinit(cfg);

    return 0;
}

int RockitHwMpi::enableScaleDec(int scaleMode) {
    MpiCodecContext* ctx = (MpiCodecContext*)mCtx;
    MppCtx mpp_ctx  = ctx->mpp_ctx;
    MppApi *mpp_mpi = ctx->mpp_mpi;

    if (mpp_ctx == NULL || mpp_mpi == NULL)
        return -1;

    MPP_RET err = MPP_OK;
    MppDecCfg cfg;
    mpp_dec_cfg_init(&cfg);

    ALOGD("enable scale dec");

    mpp_mpi->control(mpp_ctx, MPP_DEC_GET_CFG, cfg);
    mpp_dec_cfg_set_u32(cfg, "base:enable_thumbnail", scaleMode);
    err = mpp_mpi->control(mpp_ctx, MPP_DEC_SET_CFG, cfg);
    if (err != MPP_OK) {
        ALOGE("failed to set scale mode %d", scaleMode);
        mpp_dec_cfg_deinit(cfg);
        return -1;
    }

    if (scaleMode == 2 /* SCALE_MODE_DOWN_SCALE */) {
        MppFrame frame  = NULL;

        mpp_frame_init(&frame);
        mpp_frame_set_width(frame, mWidth);
        mpp_frame_set_height(frame, mHeight);
        mpp_frame_set_hor_stride(frame, mWStride);
        mpp_frame_set_ver_stride(frame, mHStride);
        mpp_frame_set_fmt(frame, (MppFrameFormat)mFormat);
        err = mpp_mpi->control(
                mpp_ctx, MPP_DEC_GET_THUMBNAIL_FRAME_INFO, (MppParam)frame);
        if (err == MPP_OK) {
            mScaleInfo.width   = mpp_frame_get_width(frame);
            mScaleInfo.height  = mpp_frame_get_height(frame);
            mScaleInfo.hstride = mpp_frame_get_hor_stride(frame);
            mScaleInfo.vstride = mpp_frame_get_ver_stride(frame);
            mScaleInfo.format  = mpp_frame_get_fmt(frame);
            mScaleMode = scaleMode;
            ALOGD("update down-scaling config: w %d h %d hor %d ver %d fmt %x",
                   mScaleInfo.width, mScaleInfo.height, mScaleInfo.hstride,
                   mScaleInfo.vstride, mScaleInfo.format);
        } else {
            ALOGE("failed to get down-scale thumnail info, err %d", err);
        }
        mpp_frame_deinit(&frame);
    } else {
        mScaleMode = scaleMode;
    }

    mpp_dec_cfg_deinit(cfg);

    return 0;
}

}  // namespace impl
}  // namespace rockit
}  // namespace hardware
}  // namespace rockchip
}  // namespace aidl

