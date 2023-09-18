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

#include <dlfcn.h>
#include <utils/Log.h>
#include <utils/Mutex.h>

#include "RTVideoTunnel.h"

namespace android {

#define VIDEO_TUNNEL_LIB_NAME                 "librkvt_win.so"


#define WIN_CREATE_FUNC_NAME                  "rk_vt_win_create"
#define WIN_DESTROY_FUNC_NAME                 "rk_vt_win_destroy"

#define WIN_SET_ATTR_FUNC_NAME                "rk_vt_win_setAttr"
#define WIN_GET_ATTR_FUNC_NAME                "rk_vt_win_getAttr"

#define WIN_START_FUNC_NAME                   "rk_vt_win_start"
#define WIN_STOP_FUNC_NAME                    "rk_vt_win_stop"
#define WIN_FLUSH_FUNC_NAME                   "rk_vt_win_flush"

#define WIN_DEQUEUE_BUFFER_FUNC_NAME          "rk_vt_win_dequeueBuffer"
#define WIN_DEQUEUE_BUFFER_AND_WAIT_FUNC_NAME "rk_vt_win_dequeueBufferAndWait"
#define WIN_QUEUE_BUFFER_FUNC_NAME            "rk_vt_win_queueBuffer"
#define WIN_CANCEL_BUFFER_FUNC_NAME           "rk_vt_win_cancelBuffer"

#define WIN_ALLOC_SIDEBAND_STREAM_FUNC_NAME   "rk_vt_win_allocSidebandStream"

typedef int winCreateFunc(const vt_win_attr_t *attr, void **win);
typedef int winDestroyFunc(void **win);

typedef int winSetAttrFunc(void *win, const vt_win_attr_t *data);
typedef int winGetAttrFunc(void *win, vt_win_attr_t *data);

typedef int winStartFunc(void *win);
typedef int winStopFunc(void *win);
typedef int winFlushFunc(void *win);

typedef int winDequeueBufferFunc(
                void *win, vt_buffer_t **buffer, int timeout_ms, int *fence);
typedef int winDequeueBufferAndWaitFunc(void *win, vt_buffer_t **buffer);
typedef int winQueueBufferFunc(
                void *win, vt_buffer_t *buffer, int fence, int64_t expected_present_time);
typedef int winCancelBufferFunc(void *win, vt_buffer_t *buffer);

typedef int winAllocSidebandStreamFunc(void *win, buffer_handle_t *handle);

class RTVTunnelLibLoader {
 public:
    static RTVTunnelLibLoader *getInstance() {
        if (mInstance == NULL) {
            Mutex::Autolock autoLock(mLock);
            if (mInstance == NULL) {
                mInstance = new RTVTunnelLibLoader();
            }
        }

        return mInstance;
    }

    inline bool isLoadOK() {
        return mLibFd ? true : false;
    }

 private:
    RTVTunnelLibLoader() {
        mLibFd = dlopen(VIDEO_TUNNEL_LIB_NAME, RTLD_LAZY);
        if (mLibFd == NULL) {
            return;
        }
        mCreateFunc = (winCreateFunc *)dlsym(mLibFd, WIN_CREATE_FUNC_NAME);
        if(mCreateFunc == NULL) {
            ALOGE("dlsym for vtunnel create failed, dlerror: %s", dlerror());
        }

        mDestroyFunc = (winDestroyFunc *)dlsym(mLibFd, WIN_DESTROY_FUNC_NAME);
        if(mDestroyFunc == NULL) {
            ALOGE("dlsym for vtunnel destroy failed, dlerror: %s", dlerror());
        }

        mSetAttrFunc = (winSetAttrFunc *)dlsym(mLibFd, WIN_SET_ATTR_FUNC_NAME);
        if(mSetAttrFunc == NULL) {
            ALOGE("dlsym for vtunnel setAttr failed, dlerror: %s", dlerror());
        }

        mGetAttrFunc = (winGetAttrFunc *)dlsym(mLibFd, WIN_GET_ATTR_FUNC_NAME);
        if(mGetAttrFunc == NULL) {
            ALOGE("dlsym for vtunnel getAttr failed, dlerror: %s", dlerror());
        }

        mStartFunc = (winStartFunc *)dlsym(mLibFd, WIN_START_FUNC_NAME);
        if(mStartFunc == NULL) {
            ALOGE("dlsym for vtunnel start failed, dlerror: %s", dlerror());
        }

        mStopFunc = (winStopFunc *)dlsym(mLibFd, WIN_STOP_FUNC_NAME);
        if(mStopFunc == NULL) {
            ALOGE("dlsym for vtunnel stop failed, dlerror: %s", dlerror());
        }

        mFlushFunc = (winFlushFunc *)dlsym(mLibFd, WIN_FLUSH_FUNC_NAME);
        if(mFlushFunc == NULL) {
            ALOGE("dlsym for vtunnel flush failed, dlerror: %s", dlerror());
        }

        mDequeueBufferFunc = (winDequeueBufferFunc *)dlsym(mLibFd, WIN_DEQUEUE_BUFFER_FUNC_NAME);
        if(mDequeueBufferFunc == NULL) {
            ALOGE("dlsym for vtunnel dequeueBuffer failed, dlerror: %s", dlerror());
        }

        mDequeueBufferAndWaitFunc = (winDequeueBufferAndWaitFunc *)dlsym(mLibFd,
                                                                WIN_DEQUEUE_BUFFER_AND_WAIT_FUNC_NAME);
        if(mDequeueBufferAndWaitFunc == NULL) {
            ALOGE("dlsym for vtunnel dequeueBufferAndWait failed, dlerror: %s", dlerror());
        }

        mQueueBufferFunc = (winQueueBufferFunc *)dlsym(mLibFd, WIN_QUEUE_BUFFER_FUNC_NAME);
        if(mQueueBufferFunc == NULL) {
            ALOGE("dlsym for vtunnel queueBufferfailed, dlerror: %s", dlerror());
        }

        mCancelBufferFunc = (winCancelBufferFunc *)dlsym(mLibFd, WIN_CANCEL_BUFFER_FUNC_NAME);
        if(mCancelBufferFunc == NULL) {
            ALOGE("dlsym for vtunnel cancelBuffer, dlerror: %s", dlerror());
        }

        mAllocSidebandStreamFunc = (winAllocSidebandStreamFunc *)dlsym(mLibFd,
                                                             WIN_ALLOC_SIDEBAND_STREAM_FUNC_NAME);
        if(mAllocSidebandStreamFunc == NULL) {
            ALOGE("dlsym for vtunnel allocSidebandStream, dlerror: %s", dlerror());
        }
    }

    ~RTVTunnelLibLoader() {
        ALOGD("video tunnel lib loader(%p) destruct", this);
        if (mLibFd)
            dlclose(mLibFd);
    }

    class GC {
     public:
        GC() {}
        ~GC() {
            if (mInstance != NULL) {
                delete mInstance;
                mInstance = NULL;
            }
         }
     };

 public:
    winCreateFunc               *mCreateFunc;
    winDestroyFunc              *mDestroyFunc;
    winSetAttrFunc              *mSetAttrFunc;
    winGetAttrFunc              *mGetAttrFunc;
    winStartFunc                *mStartFunc;
    winStopFunc                 *mStopFunc;
    winFlushFunc                *mFlushFunc;
    winDequeueBufferFunc        *mDequeueBufferFunc;
    winDequeueBufferAndWaitFunc *mDequeueBufferAndWaitFunc;
    winQueueBufferFunc          *mQueueBufferFunc;
    winCancelBufferFunc         *mCancelBufferFunc;
    winAllocSidebandStreamFunc  *mAllocSidebandStreamFunc;
 private:
    static GC                    gc;
    static RTVTunnelLibLoader   *mInstance;
    static Mutex                 mLock;
    void                        *mLibFd;
};

RTVTunnelLibLoader* RTVTunnelLibLoader::mInstance = NULL;
Mutex RTVTunnelLibLoader::mLock;
RTVTunnelLibLoader::GC RTVTunnelLibLoader::gc;

RTVideoTunnel::RTVideoTunnel() {
    mHandle = NULL;
    mWin = NULL;
    mVTunnelImpl = RTVTunnelLibLoader::getInstance();
}

RTVideoTunnel::~RTVideoTunnel() {
    if (mHandle) {
        native_handle_delete((native_handle_t *)mHandle);
    }
}

int RTVideoTunnel::create(const vt_win_attr_t *attr) {
    int ret = 0;

    if (!mVTunnelImpl->isLoadOK())
        return -1;

    ret = mVTunnelImpl->mCreateFunc(attr, &mWin);
    if (ret)
        return ret;

    ret = mVTunnelImpl->mAllocSidebandStreamFunc(mWin, &mHandle);

    return ret;
}

int RTVideoTunnel::destroy() {
    if (!mWin)
        return -1;

    return mVTunnelImpl->mDestroyFunc(&mWin);
}

int RTVideoTunnel::setAttr(const vt_win_attr_t *attr) {
    return mVTunnelImpl->mSetAttrFunc(mWin, attr);
}

int RTVideoTunnel::getAttr(vt_win_attr_t *attr) {
    return mVTunnelImpl->mGetAttrFunc(mWin, attr);
}

int RTVideoTunnel::start() {
    return mVTunnelImpl->mStartFunc(mWin);
}

int RTVideoTunnel::stop() {
    return mVTunnelImpl->mStopFunc(mWin);
}

int RTVideoTunnel::flush() {
    return mVTunnelImpl->mFlushFunc(mWin);
}

int RTVideoTunnel::dequeueBuffer(vt_buffer_t **buffer, int timeout_ms, int *fence) {
    return mVTunnelImpl->mDequeueBufferFunc(mWin, buffer, timeout_ms, fence);
}

int RTVideoTunnel::dequeueBufferAndWait(vt_buffer_t **buffer) {
    return mVTunnelImpl->mDequeueBufferAndWaitFunc(mWin, buffer);
}

int RTVideoTunnel::queueBuffer(vt_buffer_t *buffer, int fence, int64_t expected_present_time) {
    return mVTunnelImpl->mQueueBufferFunc(mWin, buffer, fence, expected_present_time);
}

int RTVideoTunnel::cancelBuffer(vt_buffer_t *buffer) {
    return mVTunnelImpl->mCancelBufferFunc(mWin, buffer);
}

}

