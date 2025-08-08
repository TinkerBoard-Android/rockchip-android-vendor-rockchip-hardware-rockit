/*
 * Copyright 2018 The Android Open Source Project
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
#define LOG_TAG "RTSurfaceCallback"

#include <string.h>
#include <dlfcn.h>
#include <ui/GraphicBufferAllocator.h>

#include "RTSurfaceCallback.h"
#include "RTVdecExtendFeature.h"
#include "RTChips.h"
#include "RTGrallocOps.h"
#include "rt_metadata.h"
#include "video_tunnel_win.h"
#if PLATFORM_VERSION >= 12
#include "hardware/gralloc_rockchip.h"
#endif

using namespace ::android;

#define RT_MIN_BUFFER_COUNT_UNDEQUEUE      4

RTSurfaceCallback::RTSurfaceCallback()
    : mVTunnel(NULL),
      mNativeWindow(NULL),
      mUsage64Bit(0),
      mSurfaceState(SURFACE_NULL) {
    mGrallocVersion = RTChipCapDef::get()->getGrallocVersion();

    memset(&mWinCfg, 0, sizeof(mWinCfg));
}

RTSurfaceCallback::~RTSurfaceCallback() {
    ALOGD("~RTSurfaceCallback(%p) construct", this);

    if (mVTunnel) {
        mVTunnel->destroy();
        delete mVTunnel;
    }

    if (mNativeWindow.get() != NULL) {
        native_window_set_sideband_stream(mNativeWindow.get(), NULL);
        mNativeWindow.clear();
    }
}

INT32 RTSurfaceCallback::setNativeWindow(
        const sp<IGraphicBufferProducer> &bufferProducer) {
    Mutex::Autolock autoLock(mSurfaceLock);

    // In null surface setup case, we will keep old surface so that video chain
    // can free all surface buffer later.
    // Add one more surface flag to indicates that player in null surface case.
    if (bufferProducer == NULL) {
        mSurfaceState = SURFACE_NULL;
        return 0;
    }

    UINT64 oldId, newId;
    if (mSurfaceState != SURFACE_NULL && mNativeWindow.get() != NULL
            && bufferProducer->getUniqueId(&newId) == NO_ERROR
            && static_cast<Surface*>(mNativeWindow.get())->getUniqueId(&oldId) == NO_ERROR
            && newId == oldId) {
        ALOGD("connecting to the same surface. Nothing to do.");
        return 0;
    }

    status_t err = OK;
    sp<Surface> newSurface = new Surface(bufferProducer, true);
    sp<ANativeWindow> newAnw = newSurface.get();

    // handle update surface, copy last surface config to new surface
    if (mSurfaceState != SURFACE_NULL && mOutBufferMap.size() > 0) {
        ALOGD("setting up new surface for %zu buffers", mOutBufferMap.size());

        // check whether the last buffer allocation is completed
        waitLastAllocationFinish();

        // Note: in case we don't connect, ensure that we don't signal the surface is
        // connected to the screen
        // we will block render before update surface, so set mSurfaceState to updating
        // means that player will stop dequeue/queue buffer.
        mSurfaceState = SURFACE_UPDATING;

        // no need to reconnect as we will dequeue all buffers
        native_window_set_buffers_dimensions(newAnw.get(), mWinCfg.width, mWinCfg.height);
        native_window_set_buffers_format(newAnw.get(), mWinCfg.format);
        native_window_set_buffers_data_space(newAnw.get(), (android_dataspace_t)mWinCfg.dataSpace);
        native_window_set_usage(newAnw.get(), mWinCfg.usage);
        native_window_set_scaling_mode(newAnw.get(), 1);
        native_window_set_crop(newAnw.get(), &mWinCfg.crop);
        native_window_set_buffer_count(newAnw.get(), mOutBufferMap.size());

        // attach all allocated buffers to the new surface.
        for (auto it : mOutBufferMap) {
            RTBufferInfo *bufferInfo = &it.second;
            ANativeWindowBuffer *buf =
                    static_cast<ANativeWindowBuffer *>(bufferInfo->mGraphicBuffer);
            err = newSurface->attachBuffer(buf);
            if (err != OK) {
                ALOGE("failed to attach buffer %p to new surface, err %d", buf, err);
                break;
            }

            // cancel undequeued buffers to new surface
            if (bufferInfo->mStatus == RTBufferInfo::OWNED_BY_NATIVE_WINDOW) {
                err = newAnw->cancelBuffer(newAnw.get(), buf, -1);
                if (err != OK) {
                    ALOGE("failed to cancel buffer %p to new surface, err %d", buf, err);
                    break;;
                }
            }
        }
    }

    mSurfaceState = SURFACE_READY;
    // notify that player is ready to do surface ops.
    mSurfaceCondition.broadcast();

    mNativeWindow = newAnw;

    return err;
}

INT32 RTSurfaceCallback::connect(INT32 mode) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    (void)mode;
    if (getNativeWindow() == NULL)
        return -1;

    return native_window_api_connect(mNativeWindow.get(), NATIVE_WINDOW_API_MEDIA);
}

INT32 RTSurfaceCallback::disconnect(INT32 mode) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    (void)mode;
    if (getNativeWindow() == NULL)
        return -1;

    // if native window disconnect. we need clear old buffer,
    // so we should flush the sideband win for clear buffer maps.
    if (mVTunnel && mVTunnel->getWin()) {
        mVTunnel->flush();
    }

    return native_window_api_disconnect(mNativeWindow.get(), NATIVE_WINDOW_API_MEDIA);
}

INT32 RTSurfaceCallback::allocateBuffer(RTNativeWindowBufferInfo *info) {
    INT32                       ret = 0;
    buffer_handle_t             bufferHandle = NULL;
    ANativeWindowBuffer        *buf = NULL;
    vt_buffer_t                *vtBuf = NULL;

    memset(info, 0, sizeof(RTNativeWindowBufferInfo));
    if (mVTunnel && mVTunnel->getWin()) {
        ret = mVTunnel->dequeueBufferAndWait(&vtBuf);
        if (vtBuf) {
            bufferHandle = vtBuf->handle;
        }
    } else {
        if (getNativeWindow() == NULL)
            return -1;

        ret = native_window_dequeue_buffer_and_wait(mNativeWindow.get(), &buf);
        if (buf) {
            bufferHandle = buf->handle;
        }

    }

    if (bufferHandle) {
        if (mVTunnel && mVTunnel->getWin()) {
            info->windowBuf = (void *)vtBuf;
        } else {
            info->windowBuf = (void *)buf;
        }

        // use buffer_handle binder
        info->name = 0xFFFFFFFE;
        info->size = RTGrallocOps::getInstance()->getAllocationSize(bufferHandle);
        info->dupFd = RTGrallocOps::getInstance()->getShareFd(bufferHandle);

        // insert buffer into map
        mOutBufferMap[(void *)bufferHandle] = { RTBufferInfo::OWNED_BY_US, buf };
    } else {
        ALOGE("failed to allocate graphicBuffer, err %d", ret);
    }

    return ret;
}

INT32 RTSurfaceCallback::freeBuffer(void *buf, INT32 fence) {
    ALOGV("%s %d buf=%p in", __FUNCTION__, __LINE__, buf);
    INT32 ret = 0;
    if (mVTunnel && mVTunnel->getWin()) {
        ret = mVTunnel->cancelBuffer((vt_buffer_t *)buf);
    } else {
        if (getNativeWindow() == NULL)
            return -1;

        ret = mNativeWindow->cancelBuffer(mNativeWindow.get(), (ANativeWindowBuffer *)buf, fence);
        if (ret == OK) {
            updateOutBufferStatus(buf, RTBufferInfo::OWNED_BY_NATIVE_WINDOW);
        }
    }

    return ret;
}

INT32 RTSurfaceCallback::remainBuffer(void *buf, INT32 fence) {
    ALOGV("%s %d buf=%p in", __FUNCTION__, __LINE__, buf);
    INT32 ret = 0;
    if (mVTunnel && mVTunnel->getWin()) {
        ret = mVTunnel->cancelBuffer((vt_buffer_t *)buf);
    } else {
        if (getNativeWindow() == NULL)
            return -1;

        ret = mNativeWindow->cancelBuffer(mNativeWindow.get(), (ANativeWindowBuffer *)buf, fence);
        if (ret == OK) {
            updateOutBufferStatus(buf, RTBufferInfo::OWNED_BY_NATIVE_WINDOW);
        }
    }

    return ret;
}

INT32 RTSurfaceCallback::queueBuffer(void *buf, INT32 fence) {
    ALOGV("%s %d buf=%p in", __FUNCTION__, __LINE__, buf);
    INT32 ret = 0;

    if (mVTunnel && mVTunnel->getWin()) {
        ret = mVTunnel->queueBuffer((vt_buffer_t *)buf, fence, 0);
    } else {
        if (getNativeWindow() == NULL)
            return -1;

        // disable surface ops utils surface update finish
        waitSurfaceProcessFinishIfNeeded();

        ret = mNativeWindow->queueBuffer(mNativeWindow.get(), (ANativeWindowBuffer *)buf, fence);
        if (ret == OK) {
            updateOutBufferStatus(buf, RTBufferInfo::OWNED_BY_NATIVE_WINDOW);
        }
    }
    return ret;
}

INT32 RTSurfaceCallback::dequeueBuffer(void **buf) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    (void)buf;
    return 0;
}

INT32 RTSurfaceCallback::dequeueBufferAndWait(RTNativeWindowBufferInfo *info) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    INT32                       ret = 0;
    buffer_handle_t             bufferHandle = NULL;
    ANativeWindowBuffer *buf = NULL;
    vt_buffer_t *vtBuf = NULL;

    memset(info, 0, sizeof(RTNativeWindowBufferInfo));
    if (mVTunnel && mVTunnel->getWin()) {
        ret = mVTunnel->dequeueBufferAndWait(&vtBuf);
        if (vtBuf) {
            bufferHandle = vtBuf->handle;
        }
    } else {
        if (getNativeWindow() == NULL)
            return -1;

        // disable surface ops utils surface update finish
        waitSurfaceProcessFinishIfNeeded();

        ret = native_window_dequeue_buffer_and_wait(mNativeWindow.get(), &buf);
        if (buf) {
            bufferHandle = buf->handle;
            updateOutBufferStatus(buf, RTBufferInfo::OWNED_BY_US);
        }
    }

    if (bufferHandle) {
        if (mVTunnel && mVTunnel->getWin()) {
            info->windowBuf = (void *)vtBuf;
        } else {
            info->windowBuf = (void *)buf;
        }
    }
    return ret;
}

INT32 RTSurfaceCallback::mmapBuffer(RTNativeWindowBufferInfo *info, void **ptr) {
    status_t err = OK;
    ANativeWindowBuffer *buf = NULL;
    void *tmpPtr = NULL;

    if (info->windowBuf == NULL || ptr == NULL) {
        ALOGE("lockBuffer bad value, windowBuf=%p, &ptr=%p", info->windowBuf, ptr);
        return RT_ERR_VALUE;
    }

    if (mVTunnel && mVTunnel->getWin())
        return RT_ERR_UNSUPPORT;

    buf = static_cast<ANativeWindowBuffer *>(info->windowBuf);

    sp<GraphicBuffer> graphicBuffer(GraphicBuffer::from(buf));
    err = graphicBuffer->lock(GRALLOC_USAGE_SW_WRITE_OFTEN, &tmpPtr);
    if (err != OK) {
        ALOGE("graphicBuffer lock failed err - %d", err);
        return RT_ERR_BAD;
    }

    *ptr = tmpPtr;

    return RT_OK;
}

INT32 RTSurfaceCallback::munmapBuffer(void **ptr, INT32 size, void *buf) {
    status_t err = OK;
    (void)ptr;
    (void)size;

    if (mVTunnel && mVTunnel->getWin())
        return RT_ERR_UNSUPPORT;

    sp<GraphicBuffer> graphicBuffer(
            GraphicBuffer::from(static_cast<ANativeWindowBuffer *>(buf)));
    err = graphicBuffer->unlock();
    if (err != OK) {
        ALOGE("graphicBuffer unlock failed err - %d", err);
        return RT_ERR_BAD;
    }

    return RT_OK;
}

INT32 RTSurfaceCallback::setCrop(
        INT32 left,
        INT32 top,
        INT32 right,
        INT32 bottom) {
    ALOGV("%s %d in crop(%d,%d,%d,%d)", __FUNCTION__, __LINE__, left, top, right, bottom);
    android_native_rect_t crop;

    if (mVTunnel && mVTunnel->getWin()) {
        vt_win_attr_t attr;
        mVTunnel->getAttr(&attr);
        attr.left = left;
        attr.top = top;
        attr.right = right;
        attr.bottom = bottom;
        return mVTunnel->setAttr(&attr);
    }

    crop.left = left;
    crop.top = top;
    crop.right = right;
    crop.bottom = bottom;

    if (getNativeWindow() == NULL)
        return -1;

    mWinCfg.crop = crop;
    return native_window_set_crop(mNativeWindow.get(), &crop);
}

INT32 RTSurfaceCallback::setUsage(INT32 usage) {
    ALOGV("%s %d in usage=0x%x", __FUNCTION__, __LINE__, usage);
    if (getNativeWindow() == NULL)
        return -1;

    UINT64 usage64 = usage;

    // For 3288 and 3399, Setting buffer with cache can reduce the time
    // required for SurfaceFlinger_NV12-10bit to 16bit conversion
    if (RTChipCapDef::get()->getChipType() == RK_CHIP_3399 ||
        RTChipCapDef::get()->getChipType() == RK_CHIP_3288) {
        usage64 |= GRALLOC_USAGE_SW_READ_OFTEN | GRALLOC_USAGE_SW_WRITE_OFTEN;
    }

    // For rk356x, RGA rotation and scaling maybe used for render, so
    // allocate output buffer within 4G to avoid rga2 error.
    if (RTChipCapDef::get()->getChipType() == RK_CHIP_356X) {
        usage64 |= RK_GRALLOC_USAGE_WITHIN_4G;
    }

    /* filter out possible invalid usage in gralloc 4.0 */
    if (mGrallocVersion == 4 && (usage64 & 0x3000000)) {
        usage64 &= ~0x3000000;
    }

    if (mUsage64Bit > 0) {
        usage64 |= (mUsage64Bit & 0xFFFFFFFF00000000);
        ALOGD("use 64bit usage 0x%llx", (long long)usage64);
    }

    mWinCfg.usage = usage64;
    return native_window_set_usage(mNativeWindow.get(), usage64);;
}

INT32 RTSurfaceCallback::setScalingMode(INT32 mode) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    if (getNativeWindow() == NULL)
        return -1;

    mWinCfg.scalingMode = mode;
    return native_window_set_scaling_mode(mNativeWindow.get(), mode);;
}

INT32 RTSurfaceCallback::setDataSpace(INT32 dataSpace) {
    ALOGV("%s %d in dataSpace=0x%x", __FUNCTION__, __LINE__, dataSpace);
    if (getNativeWindow() == NULL)
        return -1;

    mWinCfg.dataSpace = dataSpace;
    return native_window_set_buffers_data_space(mNativeWindow.get(), (android_dataspace_t)dataSpace);
}

INT32 RTSurfaceCallback::setTransform(INT32 transform) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    if (getNativeWindow() == NULL)
        return -1;

    mWinCfg.transform = transform;
    return native_window_set_buffers_transform(mNativeWindow.get(), transform);
}

INT32 RTSurfaceCallback::setSwapInterval(INT32 interval) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    (void)interval;
    return 0;
}

INT32 RTSurfaceCallback::setBufferCount(INT32 bufferCount) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    if (getNativeWindow() == NULL)
        return -1;

    mWinCfg.bufferCount = bufferCount;
    return native_window_set_buffer_count(mNativeWindow.get(), bufferCount);
}

INT32 RTSurfaceCallback::setBufferGeometry(
        INT32 width,
        INT32 height,
        INT32 format) {
    ALOGV("%s %d in width=%d, height=%d, format=0x%x", __FUNCTION__, __LINE__, width, height, format);
    if (getNativeWindow() == NULL)
        return -1;

    native_window_set_buffers_dimensions(mNativeWindow.get(), width, height);
    native_window_set_buffers_format(mNativeWindow.get(), format);
    if (mVTunnel && mVTunnel->getWin()) {
        vt_win_attr_t attr;
        mVTunnel->getAttr(&attr);
        attr.width = width;
        attr.height = height;
        attr.format = format;
        return mVTunnel->setAttr(&attr);
    }

    mWinCfg.width = width;
    mWinCfg.height = height;
    mWinCfg.format = format;

    return 0;
}

INT32 RTSurfaceCallback::setSidebandStream(RTSidebandInfo info) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    status_t err = OK;

    if (getNativeWindow() == NULL)
        return -1;

    if (!mVTunnel) {
        vt_win_attr_t attr;

        mVTunnel = new RTVideoTunnel();
        memset(&attr, 0, sizeof(vt_win_attr_t));
        attr.struct_size = sizeof(vt_win_attr_t);
        attr.struct_ver = 0;
        attr.left = info.left;
        attr.top = info.top;
        attr.right = info.right;
        attr.bottom = info.bottom;
        attr.usage = info.usage;
        attr.width = info.width;
        attr.height = info.height;
        attr.format = info.format;
        attr.data_space = info.dataSpace;
        attr.compress_mode = info.compressMode;
        attr.transform = info.transform;
        attr.buffer_cnt = info.bufferCnt;
        attr.remain_cnt = info.remainCnt;
        attr.native_window = mNativeWindow.get();
        err = mVTunnel->create(&attr);
        if (err != 0) {
            ALOGE("sideband winow set attr failed: %s (%d)", strerror(-err), -err);
            return err;
        }

        err = native_window_set_sideband_stream(mNativeWindow.get(), (native_handle_t *)mVTunnel->getHandle());
        if (err != 0) {
            ALOGE("native_window_set_sideband_stream failed: %s (%d)", strerror(-err), -err);
            return err;
        }
    }

    return 0;
}

INT32 RTSurfaceCallback::renderBlackFrame() {
    INT32 err = 0;
    RTNativeWindowBufferInfo info;
    INT32 rWidth = 16, rHeight = 16;
    void *img = NULL;

    err = setBufferGeometry(rWidth, rHeight, 0x15 /* HAL_PIXEL_FORMAT_YCrCb_NV12 */);
    if (err) {
        ALOGE("renderBlackFrame: setBufferGeometry failed: %s (%d)", strerror(-err), -err);
        return err;
    }

    err = dequeueBufferAndWait(&info);
    if (err) {
        ALOGE("renderBlackFrame: dequeueBuffer failed: %s (%d)", strerror(-err), -err);
        goto error;
    }

    err = mmapBuffer(&info, &img);
    if (err) {
        ALOGE("renderBlackFrame: mmap failed: %s (%d)", strerror(-err), -err);
        goto error;
    }

    // Fill the buffer with a 16x16 checkerboard pattern.
    memset(img, 0x10, rWidth * rHeight);
    memset((INT8 *)img + rWidth * rHeight, 0x80, rWidth * rHeight / 2);

    munmapBuffer(&img, 0, info.windowBuf);

    err = queueBuffer(info.windowBuf, -1);
    if (err) {
        ALOGE("renderBlackFrame: queueBuffer failed: %s (%d)", strerror(-err), -err);
        goto error;
    }

error:
    if (info.windowBuf) {
        freeBuffer(info.windowBuf, -1);
        info.windowBuf = NULL;
    }

    return err;
}

buffer_handle_t RTSurfaceCallback::buf2hnl(void *buf) {
    buffer_handle_t handle;

    if (mVTunnel && mVTunnel->getWin()) {
        handle = ((vt_buffer_t *)buf)->handle;
    } else {
        handle = ((ANativeWindowBuffer *)buf)->handle;
    }
    return handle;
}

void RTSurfaceCallback::waitSurfaceProcessFinishIfNeeded() {
    Mutex::Autolock autoLock(mSurfaceLock);
    if (mSurfaceState == SURFACE_UPDATING) {
        mSurfaceCondition.wait(mSurfaceLock);
    }
}

void RTSurfaceCallback::waitLastAllocationFinish() {
    static INT32 kMaxRetryCnt = 100;
    INT32 retry = 0;

    auto getSurfaceSiteCount =
            [](std::unordered_map<void*, RTBufferInfo> bufferMap) -> INT32 {
        INT32 count = 0;
        for (auto it : bufferMap) {
            RTBufferInfo *bufferInfo = &it.second;
            if (bufferInfo->mStatus == RTBufferInfo::OWNED_BY_NATIVE_WINDOW) {
                count++;
            }
        }
        return count;
    };

    while (true) {
        if (mOutBufferMap.size() >= mWinCfg.bufferCount ||
            getSurfaceSiteCount(mOutBufferMap) >= (mWinCfg.reservedCount - 1)) {
            break;
         }
         if ((++retry) > kMaxRetryCnt) {
            ALOGE("failure allocation, %zu/%d", mOutBufferMap.size(), mWinCfg.bufferCount);
            break;
         }
         usleep(5 * 1000);
    };
}

void RTSurfaceCallback::updateOutBufferStatus(void *buf, INT32 status) {
    ANativeWindowBuffer *winBuf = static_cast<ANativeWindowBuffer *>(buf);

    auto it = mOutBufferMap.find((void *)winBuf->handle);
    if (it != mOutBufferMap.end()) {
        RTBufferInfo *bufferInfo = &it->second;
        bufferInfo->mStatus = static_cast<RTBufferInfo::Status>(status);
        bufferInfo->mGraphicBuffer = buf;
    }
}

INT32 RTSurfaceCallback::query(INT32 cmd, INT32 *param) {
    ALOGV("%s %d in", __FUNCTION__, __LINE__);
    INT32 ret = RT_OK;

    switch (cmd) {
      case RT_SURFACE_QUERY_MIN_UNDEQUEUED_BUFFERS : {
        if (getNativeWindow() == NULL)
            return -1;

        INT32 reserved = 0;

        ret = mNativeWindow->query(mNativeWindow.get(), cmd, &reserved);
        if (ret == RT_OK) {
            if (reserved < RT_MIN_BUFFER_COUNT_UNDEQUEUE) {
                reserved = RT_MIN_BUFFER_COUNT_UNDEQUEUE;
            }
            mWinCfg.reservedCount = reserved;
        }
      } break;
      case RT_SURFACE_CMD_SET_HDR_META : {
        RTHdrMeta *hdrMeta = (RTHdrMeta *)param;
        int64_t offset = (int64_t)hdrMeta->offset;
        buffer_handle_t handle = buf2hnl(hdrMeta->buf);

        ret = RTVdecExtendFeature::configFrameHdrDynamicMeta(handle, offset);
      } break;
      case RT_SURFACE_CMD_GET_OS_USAGE_INFO : {
        RTUsageInfo *usageInfo = (RTUsageInfo *)param;
        switch (usageInfo->key) {
#if PLATFORM_VERSION >= 12
          case RT_USAGE_STRIDE_SUPPORT: {
            if (mGrallocVersion == 4) {
                usageInfo->value = 1;
                ret = RT_OK;
            } else {
                ret = RT_ERR_UNSUPPORT;
            }
          } break;
#endif
#ifdef GRALLOC_USAGE_DYNAMIC_HDR
          case RT_USAGE_HDR_META: {
            usageInfo->value = GRALLOC_USAGE_DYNAMIC_HDR;
            ret = RT_OK;
          } break;
#endif
          default: {
            ret = RT_ERR_UNSUPPORT;
          } break;
        }
      } break;
      case RT_SURFACE_CMD_GET_HDR_META : {

      } break;
      case RT_SURFACE_CMD_SET_SCALE_META : {
        RTScaleMeta *scaleMeta = (RTScaleMeta *)param;
        buffer_handle_t handle = buf2hnl(scaleMeta->buf);

        ret = RTVdecExtendFeature::configFrameScaleMeta(handle, scaleMeta);
      } break;
      case RT_SURFACE_CMD_GET_SCALE_META : {
        RTScaleMeta *scaleMeta = (RTScaleMeta *)param;
        buffer_handle_t handle = buf2hnl(scaleMeta->buf);

        scaleMeta->request = RTVdecExtendFeature::checkNeedScale(handle);
      } break;
      case RT_SURFACE_CMD_SET_64BIT_USAGE: {
        if (mGrallocVersion == 4) {
            UINT64 usage = *((UINT64 *)param);
            mUsage64Bit = usage;
            ret = RT_OK;
        } else {
            ret = RT_ERR_UNSUPPORT;
        }
      } break;
      case RT_SURFACE_CMD_GET_NEW_SURFACE: {
        // In null surface setup case, we will keep old surface so that the
        // video chain can free all surface buffer later.
        if (mSurfaceState == SURFACE_READY) {
            *((void **)param) = mNativeWindow.get();
        } else {
            *((void **)param) = NULL;
        }
        ret = RT_OK;
        break;
      }
      default : {
        ret = RT_ERR_UNSUPPORT;
      } break;
    }

    return ret;
}

void* RTSurfaceCallback::getNativeWindow() {
    return (void *)mNativeWindow.get();
}

