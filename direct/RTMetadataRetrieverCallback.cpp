/*
 * Copyright 2020 Rockchip Electronics Co. LTD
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
#define LOG_TAG "RTMetadataRetrieverCallback"
#include <utils/Log.h>

#include <cmath>
#include <vector>
#include <private/media/VideoFrame.h>
#include <binder/MemoryBase.h>
#include <binder/MemoryHeapBase.h>
#include <media/openmax/OMX_IVCommon.h>
#include <media/stagefright/ColorConverter.h>
#include <ui/GraphicBufferAllocator.h>

#include "RTMetadataRetrieverCallback.h"
#include "RTLibDefine.h"
#include "RTMediaMetaKeys.h"
#include "RTGrallocOps.h"
#include "RTChips.h"
#include "im2d.h"
#include "RockchipRga.h"

#if PLATFORM_VERSION >= 12
#include "hardware/gralloc_rockchip.h"
#endif

#if PLATFORM_VERSION >= 11
#include <FrameCaptureLayer.h>
#endif

namespace android {

#ifndef RK_FORMAT_YCrCb_444_SP
#define RK_FORMAT_YCrCb_444_SP 0x33 << 8
#endif

struct MetaDataCallBackCtx {
    int mSrcFormat;     // rt type input format
    int mDstFormat;     // omx type output format
    int mVideoWidth;
    int mVideoHeight;
    int mFrameWidth;
    int mFrameHeight;
    int mRotation;

    std::vector<sp<IMemory> > mFrames;
    void *mFrameBuffer;

    // For HDR thumbnail support
#if PLATFORM_VERSION >= 11
    sp<FrameCaptureLayer> mCaptureLayer;
#else
    void *mCaptureLayer;
#endif
};

struct FormatTypeMap {;
    int rtFmt;
    int omxFmt;
    int rgaFmt;
};

static const FormatTypeMap kFormatTypeMap[] = {
    { RT_FMT_YUV420SP,       OMX_COLOR_FormatYUV420SemiPlanar,   RK_FORMAT_YCrCb_420_SP },
    { RT_FMT_YUV420P,        OMX_COLOR_FormatYUV420Planar,       RK_FORMAT_YCrCb_420_P },
    { RT_FMT_YUV420SP_10BIT, OMX_COLOR_FormatUnused,             RK_FORMAT_YCrCb_420_SP_10B },
    { RT_FMT_YUV422SP,       OMX_COLOR_FormatYUV422PackedPlanar, RK_FORMAT_YCrCb_422_SP },
    { RT_FMT_YUV422P,        OMX_COLOR_FormatYUV422Planar,       RK_FORMAT_YCrCb_422_P },
    { RT_FMT_YUV422SP_10BIT, OMX_COLOR_FormatUnused,             RK_FORMAT_YCrCb_422_SP_10B },
    { RT_FMT_YUV444SP,       OMX_COLOR_FormatYUV444Interleaved,  RK_FORMAT_YCrCb_444_SP },
    { RT_FMT_YUV444SP_10BIT, OMX_COLOR_FormatUnused,             RK_FORMAT_UNKNOWN },
    { RT_FMT_RGB565,         OMX_COLOR_Format16bitRGB565,        RK_FORMAT_RGB_565 },
    { RT_FMT_ARGB8888,       OMX_COLOR_Format32bitARGB8888,      RK_FORMAT_ARGB_8888 },
    { RT_FMT_RGBA8888,       OMX_COLOR_Format32BitRGBA8888,      RK_FORMAT_RGBA_8888 },
};

static const size_t kNumFormatType = sizeof(kFormatTypeMap) / sizeof(kFormatTypeMap[0]);

static MetaDataCallBackCtx* getContext(void* context) {
    MetaDataCallBackCtx* ctx = static_cast<MetaDataCallBackCtx*>(context);
    return ctx;
}

int convertColorFormat(int rtFmt, bool dstRgaType) {
    int i;
    for (i = 0; i < kNumFormatType; ++i) {
        if (kFormatTypeMap[i].rtFmt == rtFmt)
            break;
    }

    if (i == kNumFormatType)
        return dstRgaType ? RK_FORMAT_UNKNOWN : OMX_COLOR_FormatUnused;

    return dstRgaType ? kFormatTypeMap[i].rgaFmt : kFormatTypeMap[i].omxFmt;
}

int convertOmxFormat(int omxFmt, bool dstRgaType) {
    int i;
    for (i = 0; i < kNumFormatType; ++i) {
        if (kFormatTypeMap[i].omxFmt == omxFmt)
            break;
    }

    if (i == kNumFormatType)
        return dstRgaType ? RK_FORMAT_UNKNOWN : -1;

    return dstRgaType ? kFormatTypeMap[i].rgaFmt : kFormatTypeMap[i].rtFmt;
}

uint8_t fetchData(uint8_t *line, uint32_t num) {
    uint32_t offset = 0;
    uint32_t value = 0;

    offset = (num * 2) & 7;
    value = (line[num * 10 / 8] >> offset) | (line[num * 10 / 8 + 1] << (8 - offset));

    value = (value & 0x3ff) >> 2;

    return (uint8_t)value;
}

void convert10bitTo8bit(uint8_t *src, uint8_t *dst, int width, int height) {
    uint8_t *srcBase = src;
    uint8_t *dstBase = dst;

    int i = 0, j = 0;

    for (i = 0; i < height; i++) {
        for (j = 0; j < width; j++)
            dst[j] = fetchData(src, j);
        dst += width;
        src += width;
    }

    src = srcBase + width * height;
    dst = dstBase + width * height;

    for (i = 0; i < height / 2; i++) {
        for (j = 0; j < width; j++)
            dst[j] = fetchData(src, j);
        dst += width;
        src += width;
    }
}

RTMetadataRetrieverCallback::RTMetadataRetrieverCallback() {
    MetaDataCallBackCtx* ctx = new MetaDataCallBackCtx();
    assert(ctx != NULL);

    ctx->mVideoWidth  = 0;
    ctx->mVideoHeight = 0;
    ctx->mFrameWidth  = 0;
    ctx->mFrameHeight = 0;
    ctx->mRotation    = 0;
    ctx->mSrcFormat   = RT_FMT_YUV420SP;
    ctx->mDstFormat   = OMX_COLOR_Format16bitRGB565;
    ctx->mFrameBuffer = NULL;

    mCtx = static_cast<void*>(ctx);
}

RTMetadataRetrieverCallback::~RTMetadataRetrieverCallback() {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (ctx->mFrameBuffer != NULL) {
        GraphicBufferAllocator::get().free((buffer_handle_t)ctx->mFrameBuffer);
        ctx->mFrameBuffer = NULL;
    }
    if (ctx != NULL) {
        ctx->mFrames.clear();

        delete ctx;
        ctx = NULL;
    }
}

int RTMetadataRetrieverCallback::init(RtMetaData* meta) {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (meta == NULL || ctx == NULL)
        return -1;

    int videoWidth  = 0;
    int videoHeight = 0;
    int frameWidth  = 0;
    int frameHeight = 0;
    int srcFormat   = 0;
    int dstFormat   = 0;
    int rotation    = 0;

    meta->findInt32(kKeyVCodecWidth, &videoWidth);
    meta->findInt32(kKeyVCodecHeight, &videoHeight);
    meta->findInt32(kKeyFrameW, &frameWidth);
    meta->findInt32(kKeyFrameH, &frameHeight);

    if (!videoWidth || !videoHeight || !frameWidth || !frameHeight) {
        ALOGE("failed to get valid video size in meta, w %d h %d hor %d ver %d",
              videoWidth, videoHeight, frameWidth, frameHeight);
        return -1;
    }

    if (!meta->findInt32(kKeyCodecFormat, &srcFormat)) {
        srcFormat = RT_FMT_YUV420SP;
        ALOGD("not find src format in meta, use NV12 for default");
    }

    if (!meta->findInt32(kRetrieverDstColorFormat, &dstFormat)) {
        dstFormat = OMX_COLOR_Format16bitRGB565;
        ALOGD("not find dst format in meta, use RGB56 for default");
    }

    if (!meta->findInt32(kKeyVCodecRotation, &rotation)) {
        rotation = 0;
    }

    ctx->mVideoWidth  = videoWidth;
    ctx->mVideoHeight = videoHeight;
    ctx->mFrameWidth  = frameWidth;
    ctx->mFrameHeight = frameHeight;
    ctx->mSrcFormat   = srcFormat;
    ctx->mDstFormat   = dstFormat;
    ctx->mRotation    = rotation;

    ALOGV("init Stride(%dx%d), Video(%dx%d), SrcFmt %d DstFmt %d Rotation %d",
           ctx->mFrameWidth, ctx->mFrameHeight, ctx->mVideoWidth, ctx->mVideoHeight,
           ctx->mSrcFormat, ctx->mDstFormat, ctx->mRotation);

    return 0;
}

sp<Surface> RTMetadataRetrieverCallback::initSurface() {
#if PLATFORM_VERSION >= 11
    MetaDataCallBackCtx* ctx = getContext(mCtx);

    // create the consumer listener interface, and hold sp so that this
    // interface lives as long as the GraphicBufferSource.
    sp<FrameCaptureLayer> captureLayer = new FrameCaptureLayer();
    if (captureLayer->init() != OK) {
        ALOGE("failed to init capture layer");
        return NULL;
    }
    ctx->mCaptureLayer = captureLayer;

    return captureLayer->getSurface();
#endif
    return NULL;
}

int RTMetadataRetrieverCallback::captureSurface() {
#if PLATFORM_VERSION >= 11
    sp<GraphicBuffer> outBuffer;
    MetaDataCallBackCtx* ctx = getContext(mCtx);

    VideoFrame *frame = static_cast<VideoFrame*>(mFrameMemory->unsecurePointer());

    auto captureFormat = [](int format) -> ui::PixelFormat {
        switch (format) {
            case OMX_COLOR_Format16bitRGB565:   return ui::PixelFormat::RGB_565;
            case OMX_COLOR_Format32BitRGBA8888: return ui::PixelFormat::RGBA_8888;
            case OMX_COLOR_Format32bitBGRA8888: return ui::PixelFormat::BGRA_8888;
            default: {
                ALOGE("Unsupported format %d, set default RGB565", format);
                break;
            }
        }
        return ui::PixelFormat::RGB_565;
    };

    status_t err = ctx->mCaptureLayer->capture(
            captureFormat(ctx->mDstFormat),
            Rect(0, 0, frame->mWidth, frame->mHeight), &outBuffer);

    if (err != OK) {
        ALOGE("failed to capture layer (err %d)", err);
        return err;
    }

    ALOGV("capture: %dx%d, format %d, stride %d",
            outBuffer->getWidth(),
            outBuffer->getHeight(),
            outBuffer->getPixelFormat(),
            outBuffer->getStride());

    uint8_t *base;
    int32_t outBytesPerPixel, outBytesPerStride;
    err = outBuffer->lock(
            GraphicBuffer::USAGE_SW_READ_OFTEN,
            reinterpret_cast<void**>(&base),
            &outBytesPerPixel,
            &outBytesPerStride);
    if (err != OK) {
        ALOGE("failed to lock graphic buffer: err %d", err);
        return err;
    }

    uint8_t *dst = frame->getFlattenedData();
    for (size_t y = 0 ; y < fmin(frame->mHeight, outBuffer->getHeight()) ; y++) {
        memcpy(dst, base, fmin(frame->mWidth, outBuffer->getWidth()) * frame->mBytesPerPixel);
        dst += frame->mRowBytes;
        base += outBuffer->getStride() * frame->mBytesPerPixel;
    }
    outBuffer->unlock();
#endif
    return OK;
}

int RTMetadataRetrieverCallback::fillVideoFrameWithRga(uint8_t *srcAddr, int32_t srcFd) {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (ctx == NULL)
        return -1;

    int32_t width   = ctx->mVideoWidth;
    int32_t height  = ctx->mVideoHeight;
    int32_t hstride = ctx->mFrameWidth;
    int32_t vstride = ctx->mFrameHeight;

    int32_t srcFormat = convertColorFormat(ctx->mSrcFormat, true /*dstRgaType*/);
    if (srcFormat == RK_FORMAT_UNKNOWN) {
        ALOGE("[RgaBlit]: unsupport src format %d", ctx->mSrcFormat);
        return -1;
    }

    int32_t dstFormat = convertOmxFormat(ctx->mDstFormat, true /* dstRgaType */);
    if (dstFormat == RK_FORMAT_UNKNOWN) {
        ALOGE("[RgaBlit]: unsupport dst format %d", ctx->mDstFormat);
        return -1;
    }

#if PLATFORM_VERSION >= 11
    VideoFrame *frame = static_cast<VideoFrame*>(mFrameMemory->unsecurePointer());
#else
    VideoFrame *frame = static_cast<VideoFrame*>(mFrameMemory->pointer());
#endif

    rga_buffer_t src, dst;
    rga_buffer_handle_t srcHdl, dstHdl;
    im_handle_param_t srcParam, dstParam;

    srcParam.width  = hstride;
    srcParam.height = vstride;
    srcParam.format = srcFormat;

    dstParam.width  = width;
    dstParam.height = height;
    dstParam.format = dstFormat;

    if (srcFd > 0) {
        srcHdl = importbuffer_fd(srcFd, &srcParam);
    } else {
        srcHdl = importbuffer_virtualaddr(srcAddr, &srcParam);
    }

    dstHdl = importbuffer_virtualaddr(frame->getFlattenedData(), &dstParam);

    if (!srcHdl || !dstHdl) {
        ALOGE("[RgaBlit]: failed to importbuffer_virtualaddr");
        return -1;
    }

    src = wrapbuffer_handle(srcHdl, width, height, srcFormat, hstride, vstride);
    dst = wrapbuffer_handle(dstHdl, width, height, dstFormat, width, height);

    int32_t err = imcvtcolor(src, dst, srcFormat, dstFormat);
    if (err <= 0) {
        ALOGE("[RgaBlit]: src [%04d, %04d, %04d, %04d] fmt %d", src.width,
               src.height, src.wstride, src.hstride, src.format);
        ALOGE("[RgaBlit]: dst [%04d, %04d, %04d, %04d] fmt %d", dst.width,
               dst.height, dst.wstride, dst.hstride, dst.format);
        ALOGE("[RgaBlit]: failed to imcvtcolor, err %d", err);
    }

    releasebuffer_handle(srcHdl);
    releasebuffer_handle(dstHdl);

    return (err > 0) ? 0 : -1;
}

int RTMetadataRetrieverCallback::fillVideoFrame(RtMetaData* meta) {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (meta == NULL || ctx == NULL)
        return -1;

    int err = 0;
    bool useRga = false;
    int32_t srcFd = 0;
    uint8_t *srcAddr = NULL;
    uint8_t *tempAddr = NULL;

    if (meta->findInt32(kRetrieverBufferFd, &srcFd) != RT_TRUE) {
        srcFd = 0;
    }

    if (meta->findPointer(kRetrieverBufferAddress, (void**)&srcAddr) != RT_TRUE) {
        ALOGD("%s: not find srcYuvAddr", __FUNCTION__);
        return -1;
    }

    // convert yuv420sp 10bit to yuv420sp for backward compatibility
    if (ctx->mSrcFormat == RT_FMT_YUV420SP_10BIT) {
        tempAddr = (uint8_t *)malloc(ctx->mFrameWidth * ctx->mFrameHeight * 3 / 2);
        if (tempAddr == NULL) {
            ALOGE("fail to malloc yuv address");
            return err;
        }
        convert10bitTo8bit(srcAddr, tempAddr, ctx->mFrameWidth, ctx->mFrameHeight);

        // update src format
        srcAddr = tempAddr;
        ctx->mSrcFormat = RT_FMT_YUV420SP;
    }

    ColorConverter converter(
            (OMX_COLOR_FORMATTYPE)convertColorFormat(ctx->mSrcFormat, false /* dstRgaType */),
            (OMX_COLOR_FORMATTYPE)ctx->mDstFormat);
    if (!converter.isValid()) {
        // unsupported format, try use RGA converter
        ALOGD("use RgaColorConverter");
        useRga = true;
    }

    VideoFrame *frame = NULL;
    sp<IMemory> frameMem = allocVideoFrame(useRga);
    if (frameMem.get() == NULL) {
        ALOGE("failed to alloc video frame");
        err = -1;
        goto cleanUp;
    }

#if PLATFORM_VERSION >= 11
    frame = static_cast<VideoFrame*>(frameMem->unsecurePointer());
#else
    frame = static_cast<VideoFrame*>(frameMem->pointer());
#endif
    setFrame(frameMem);

    if (ctx->mCaptureLayer != NULL) {
        err = captureSurface();
        if (err == OK) {
            goto cleanUp;
        }
        // fallback non-hdr
    }

    if (useRga) {
        err = fillVideoFrameWithRga(srcAddr, srcFd);
    } else {
        int32_t cropLeft = 0;
        int32_t cropTop = 0;
        int32_t cropRight = ctx->mVideoWidth - 1;
        int32_t cropBottom = ctx->mVideoHeight - 1;

        // convert src/input's format to dst's format
        converter.convert(
                srcAddr,
                ctx->mFrameWidth, ctx->mFrameHeight, ctx->mFrameWidth,
                cropLeft, cropTop, cropRight, cropBottom,
                frame->getFlattenedData(),
                frame->mWidth, frame->mHeight, frame->mRowBytes,
                0, 0, frame->mWidth - 1, frame->mHeight - 1);
    }

cleanUp:
    if (tempAddr) {
        free(tempAddr);
        tempAddr = NULL;
    }

    return err;
}

sp<IMemory> RTMetadataRetrieverCallback::allocVideoFrame(bool preferDmaBuf) {
    MetaDataCallBackCtx* ctx = getContext(mCtx);

    uint32_t width    = ctx->mVideoWidth;
    uint32_t height   = ctx->mVideoHeight;
    uint32_t stride   = 0;
    uint32_t rotation = ctx->mRotation;
    uint32_t bitDepth = 8;
    uint32_t bpp      = 2;
    uint32_t format   = HAL_PIXEL_FORMAT_RGB_565;

    if (ctx->mSrcFormat == RT_FMT_YUV420SP_10BIT ||
        ctx->mSrcFormat == RT_FMT_YUV422SP_10BIT ||
        ctx->mSrcFormat == RT_FMT_YUV444SP_10BIT)  {
        bitDepth = 10;
    }

    if (ctx->mDstFormat != OMX_COLOR_Format16bitRGB565) {
        bpp = 4;
        format = HAL_PIXEL_FORMAT_RGBA_8888;
    }

#if PLATFORM_VERSION >= 15
    uint32_t displayLeft = 0;
    uint32_t displayTop = 0;
    VideoFrame frame(width, height, width, height, displayLeft, displayTop,
            0, 0, rotation, bpp, bitDepth, true/*hasData*/, 0/*iccSize*/);
#elif PLATFORM_VERSION >= 13
    VideoFrame frame(width, height, width, height,
            0, 0, rotation, bpp, bitDepth, true/*hasData*/, 0/*iccSize*/);
#else
    (void)bitDepth;
    VideoFrame frame(width, height, width, height,
            0, 0, rotation, bpp, true/*hasData*/, 0/*iccSize*/);
#endif

    sp<MemoryHeapBase> heap = NULL;
    size_t size = frame.getFlattenedSize();
    buffer_handle_t bufferHandle;

    /*
     * For yuv422/yuv444 input video thumbnail request, ColorConverter not
     * support convert for that, so rga conversion is needed. We allocate
     * graphic buffer so that we can get buffer within 4G to avoid rga2 error.
     */
    if (preferDmaBuf) {
        // expand extra VideoFrame size
        size_t extraBytes = sizeof(VideoFrame);
        uint32_t expandedWith = width + std::ceil(1.0f * extraBytes / height / bpp);
        uint64_t usage = (GRALLOC_USAGE_SW_READ_OFTEN | GRALLOC_USAGE_SW_WRITE_OFTEN);

#if PLATFORM_VERSION >= 12
        // allocate buffer within 4G to avoid rga2 error
        if (RTChipCapDef::get()->getChipType() == RK_CHIP_3588 ||
            RTChipCapDef::get()->getChipType() == RK_CHIP_356X) {
            usage |= RK_GRALLOC_USAGE_WITHIN_4G;
        }
#endif

        status_t status = GraphicBufferAllocator::get().allocate(
                expandedWith, height, format, 1u /* layer count */,
                usage, &bufferHandle, &stride, "RTMetadataRetrieverClient");
        if (status == OK) {
            int32_t allocSize = RTGrallocOps::getInstance()->getAllocationSize(bufferHandle);
            if (allocSize >= size) {
                heap = new MemoryHeapBase(
                        RTGrallocOps::getInstance()->getShareFd(bufferHandle), size);
            } else {
                // fallback default ashmem allocator
                ALOGW("warning: alloc graphic size mismatch, expected %zu", size);
                GraphicBufferAllocator::get().free(bufferHandle);
            }
        }
    }

    if (heap == NULL) {
        heap = new MemoryHeapBase(size, 0, "RTMetadataRetrieverClient");
    }

    sp<IMemory> frameMem = new MemoryBase(heap, 0, size);
    if (frameMem == NULL) {
        ALOGE("not enough memory for VideoFrame size %zu", size);
        heap.clear();
        GraphicBufferAllocator::get().free(bufferHandle);
        return NULL;
    }

#if PLATFORM_VERSION >= 11
    VideoFrame *frameCopy = static_cast<VideoFrame*>(frameMem->unsecurePointer());
#else
    VideoFrame *frameCopy = static_cast<VideoFrame*>(frameMem->pointer());
#endif
    frameCopy->init(frame, NULL, 0);

    if (ctx->mFrameBuffer != NULL) {
        GraphicBufferAllocator::get().free((buffer_handle_t)ctx->mFrameBuffer);
        ctx->mFrameBuffer = NULL;
    }

    ctx->mFrameBuffer = (void*)bufferHandle;
    return frameMem;
}

void RTMetadataRetrieverCallback::freeVideoFrame(sp<IMemory> frame) {
    if (frame.get() != NULL) {
        frame.clear();
    }
}

sp<IMemory> RTMetadataRetrieverCallback::extractFrame(RTFrameRect *rect) {
    (void)rect;
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (ctx == NULL)
        return NULL;

    return ctx->mFrames.size() > 0 ? ctx->mFrames[0] : NULL;
}

sp<IMemory> RTMetadataRetrieverCallback::extractFrames() {
    return mFrameMemory;
}

}
