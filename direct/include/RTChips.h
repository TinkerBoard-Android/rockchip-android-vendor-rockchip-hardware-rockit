/*
 * Copyright 2019 Rockchip Electronics Co. LTD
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
 *
 * This class/file is defined to read video_setting_configure.xml
 * to get the information of which video formats can be hw decoder
 */

#ifndef SRC_RT_BASE_INCLUDE_RT_CHIPS_H_
#define SRC_RT_BASE_INCLUDE_RT_CHIPS_H_

#include <stdio.h>

typedef enum _RTChipType {
    RK_CHIP_UNKOWN = 0,

    // 2928 and 3036 no iep
    RK_CHIP_2928,
    RK_CHIP_3036,

    RK_CHIP_3066,
    RK_CHIP_3188,

    // iep
    RK_CHIP_3368H,
    RK_CHIP_3368A,
    RK_CHIP_3128H,
    RK_CHIP_3128M,
    RK_CHIP_312X,
    RK_CHIP_3326,

    // support 10bit chips
    RK_CHIP_10BIT_SUPPORT_BEGIN,

    // 3288 support max width to 3840
    RK_CHIP_3288,

    // support 4k chips
    RK_CHIP_4K_SUPPORT_BEGIN,
    RK_CHIP_322X_SUPPORT_BEGIN,
    RK_CHIP_3228A,
    RK_CHIP_3228B,
    RK_CHIP_3228H,
    RK_CHIP_3328,
    RK_CHIP_3229,
    RK_CHIP_322X_SUPPORT_END,
    RK_CHIP_3399,
    RK_CHIP_1126,
    RK_CHIP_3562,
    // support 8k chips
    RK_CHIP_8K_SUPPORT_BEGIN,
    RK_CHIP_356X,
    RK_CHIP_3528,
    RK_CHIP_3576,
    RK_CHIP_3588,
    RK_CHIP_8K_SUPPORT_END,

    RK_CHIP_10BIT_SUPPORT_END,

    RK_CHIP_3368,
    RK_CHIP_4K_SUPPORT_END,
} RTChipType;

typedef struct {
    const char   *chipName;
    RTChipType    chipType;
    uint32_t      grallocVersion   : 4;
    uint32_t      reserved         : 28;
} RTChipCapInfo;

class RTChipCapDef {
public:
    static RTChipCapDef *get() {
        static RTChipCapDef instance;
        return &instance;
    }

    const char* getChipName();
    RTChipType  getChipType();
    uint32_t    getGrallocVersion();

private:
    RTChipCapDef();
    ~RTChipCapDef() {};

    RTChipCapInfo *mChipCapInfo;
};

#endif  // SRC_RT_BASE_INCLUDE_RT_CHIPS_H_

