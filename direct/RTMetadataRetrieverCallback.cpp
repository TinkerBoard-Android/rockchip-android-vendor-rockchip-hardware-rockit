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

#include <vector>
#include <private/media/VideoFrame.h>
#include <binder/MemoryBase.h>
#include <binder/MemoryHeapBase.h>
#include <media/openmax/OMX_IVCommon.h>
#include <media/stagefright/ColorConverter.h>

#include "RTMetadataRetrieverCallback.h"
#include "RTLibDefine.h"
#include "RTMediaMetaKeys.h"

#if PLATFORM_VERSION >= 11
#include <FrameCaptureLayer.h>
#endif

namespace android {

struct MetaDataCallBackCtx {
    int mSrcFormat;     // rt type input format
    int mDstFormat;     // omx type output format
    int mVideoWidth;
    int mVideoHeight;
    int mFrameWidth;
    int mFrameHeight;
    int mRotation;

    std::vector<sp<IMemory> > mFrames;

    // For HDR thumbnail support
#if PLATFORM_VERSION >= 11
    sp<FrameCaptureLayer> mCaptureLayer;
#else
    void *mCaptureLayer;
#endif
};

static MetaDataCallBackCtx* getContext(void* context) {
    MetaDataCallBackCtx* ctx = static_cast<MetaDataCallBackCtx*>(context);
    return ctx;
}

int convertRtFormatToOMX(int src) {
    int dst = OMX_COLOR_FormatYUV420SemiPlanar;
    switch (src) {
        case RT_FMT_YUV420SP:
        case RT_FMT_YUV420SP_10BIT: // yuv420sp 10bit will convert to yuv420sp 8bit
            dst = OMX_COLOR_FormatYUV420SemiPlanar;
            break;
        case RT_FMT_RGB565:
            dst = OMX_COLOR_Format16bitRGB565;
            break;
        case RT_FMT_ARGB8888:
            dst = OMX_COLOR_Format32bitARGB8888;
            break;
        default:
            ALOGD("%s: src format = %d not support", __FUNCTION__, src);
            dst = OMX_COLOR_FormatUnused;
            break;
    }
    return dst;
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

    mCtx = static_cast<void*>(ctx);
}

RTMetadataRetrieverCallback::~RTMetadataRetrieverCallback() {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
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

    meta->findInt32(kKeyVCodecWidth, &videoWidth);
    meta->findInt32(kKeyVCodecHeight, &videoHeight);
    meta->findInt32(kKeyFrameW, &frameWidth);
    meta->findInt32(kKeyFrameH, &frameHeight);

    if (!videoWidth || !videoHeight || !frameWidth || !frameHeight) {
        ALOGE("failed to get valid video size in meta, w %d h %d hor %d ver %d",
              videoWidth, videoHeight, frameWidth, frameHeight);
        return -1;
    }

    int srcFormat = 0;
    int dstFormat = 0;
    int rotation  = 0;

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

int RTMetadataRetrieverCallback::fillVideoFrame(RtMetaData* meta) {
    MetaDataCallBackCtx* ctx = getContext(mCtx);
    if (meta == NULL || ctx == NULL)
        return -1;

    sp<IMemory> frameMem = allocVideoFrame();
    if (frameMem.get() == NULL)
        return -1;

#if PLATFORM_VERSION >= 11
    VideoFrame *frame = static_cast<VideoFrame*>(frameMem->unsecurePointer());
#else
    VideoFrame *frame = static_cast<VideoFrame*>(frameMem->pointer());
#endif
    setFrame(frameMem);

    if (ctx->mCaptureLayer != NULL) {
        int err = captureSurface();
        if (err == OK) {
            return err;
        }
        // fallback non-hdr
    }

    OMX_COLOR_FORMATTYPE srcFmt = (OMX_COLOR_FORMATTYPE)convertRtFormatToOMX(ctx->mSrcFormat);
    OMX_COLOR_FORMATTYPE dstFmt = (OMX_COLOR_FORMATTYPE)ctx->mDstFormat;

    ColorConverter converter(srcFmt, dstFmt);
    if (!converter.isValid()) {
        ALOGE("failed to create converter, maybe unsupported format");
        return -1;
    }

    uint8_t *srcAddr = 0;
    uint8_t *dstAddr = NULL;
    uint8_t *convertAddr = NULL;

    if (meta->findPointer(kRetrieverBufferAddress, (void**)&srcAddr) != RT_TRUE) {
        ALOGD("%s: not find srcYuvAddr", __FUNCTION__);
        return -1;
    }

    int32_t cropLeft, cropTop, cropRight, cropBottom;
    if (1) {
        cropLeft = cropTop = 0;
        cropRight = ctx->mVideoWidth - 1;
        cropBottom = ctx->mVideoHeight - 1;
    }

    // first. if input format is yuv420sp 10bit, convert it to yuv420sp 8bit
    if (ctx->mSrcFormat == RT_FMT_YUV420SP_10BIT) {
        dstAddr = (uint8_t *)malloc(ctx->mFrameHeight * ctx->mFrameWidth * 3 / 2);
        if (dstAddr == NULL) {
            ALOGE("fail to malloc yuv address");
            return -1;
        }
        convert10bitTo8bit(srcAddr, dstAddr, ctx->mFrameWidth, ctx->mFrameHeight);
    }

    convertAddr = (dstAddr != NULL) ? dstAddr : srcAddr;

    #if 0
    FILE *file = fopen("/data/video/test.bin", "wb");
    fwrite(convertAddr, 1, ctx->mFrameWidth * ctx->mFrameHeight * 3 / 2, file);
    fclose(file);
    #endif

    // second. convert src/input's format to dst's format
    converter.convert(
            convertAddr,
            ctx->mFrameWidth, ctx->mFrameHeight, ctx->mFrameWidth,
            cropLeft, cropTop, cropRight, cropBottom,
            frame->getFlattenedData(),
            frame->mWidth, frame->mHeight, frame->mRowBytes,
            0, 0, frame->mWidth - 1, frame->mHeight - 1);

    if (dstAddr) {
        free(dstAddr);
        dstAddr = NULL;
    }

    return 0;
}

sp<IMemory> RTMetadataRetrieverCallback::allocVideoFrame() {
    MetaDataCallBackCtx* ctx = getContext(mCtx);

    uint32_t tileWidth = 0;
    uint32_t tileHeight = 0;

    int width = ctx->mVideoWidth;
    int height = ctx->mVideoHeight;
    int rotation = ctx->mRotation;

    int bpp = (ctx->mDstFormat == OMX_COLOR_Format16bitRGB565) ? 2 : 4;
    int bitDepth = 8;

    if (ctx->mSrcFormat == RT_FMT_YUV420SP_10BIT ||
        ctx->mSrcFormat == RT_FMT_YUV422SP_10BIT)  {
        bitDepth = 10;
    }

#if PLATFORM_VERSION >= 15
    uint32_t displayLeft = 0;
    uint32_t displayTop = 0;
    VideoFrame frame(width, height, width, height, displayLeft, displayTop,
            tileWidth, tileHeight, rotation, bpp, bitDepth, true/*hasData*/, 0/*iccSize*/);
#elif PLATFORM_VERSION >= 13
    VideoFrame frame(width, height, width, height,
            tileWidth, tileHeight, rotation, bpp, bitDepth, true/*hasData*/, 0/*iccSize*/);
#else
    (void)bpp;
    (void)bitDepth;
    VideoFrame frame(width, height, width, height,
            tileWidth, tileHeight, rotation, bpp, true/*hasData*/, 0/*iccSize*/);
#endif

    size_t size = frame.getFlattenedSize();
    sp<MemoryHeapBase> heap = new MemoryHeapBase(size, 0, "RTMetadataRetrieverClient");
    sp<IMemory> frameMem = NULL;
    VideoFrame* frameCopy = NULL;
    if (heap == NULL) {
        ALOGE("failed to create MemoryDealer");
        return NULL;
    }

    frameMem = new MemoryBase(heap, 0, size);
    if (frameMem == NULL) {
        ALOGE("not enough memory for VideoFrame size %zu", size);
        heap.clear();
        return NULL;
    }

#if PLATFORM_VERSION >= 11
    frameCopy = static_cast<VideoFrame*>(frameMem->unsecurePointer());
#else
    frameCopy = static_cast<VideoFrame*>(frameMem->pointer());
#endif
    frameCopy->init(frame, NULL, 0);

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
