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

#ifndef RT_VIDEO_TUNNEL_H
#define RT_VIDEO_TUNNEL_H

#include <cutils/native_handle.h>
#include <gui/Surface.h>

#include "video_tunnel.h"

namespace android {

class RTVTunnelLibLoader;
class RTVideoTunnel
{
 public:
    RTVideoTunnel();
    ~RTVideoTunnel();

    int create(const vt_win_attr_t *attr);
    int destroy();

    int setAttr(const vt_win_attr_t *attr);
    int getAttr(vt_win_attr_t *attr);

    int start();
    int stop();
    int flush();

    int dequeueBuffer(vt_buffer_t **buffer, int timeout_ms, int *fence);
    int dequeueBufferAndWait(vt_buffer_t **buffer);
    int queueBuffer(vt_buffer_t *buffer, int fence, int64_t expected_present_time);
    int cancelBuffer(vt_buffer_t *buffer);

    buffer_handle_t getHandle() { return mHandle; }
    void *getWin() { return mWin; }

 private:
    buffer_handle_t     mHandle;
    void               *mWin;
    RTVTunnelLibLoader *mVTunnelImpl;
};

} // namespace android

#endif // RT_VIDEO_TUNNEL_H

