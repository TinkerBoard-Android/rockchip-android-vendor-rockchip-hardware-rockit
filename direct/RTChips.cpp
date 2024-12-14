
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
 */

//#define LOG_NDEBUG 0
#define LOG_TAG "RTChipCapDef"

#include "RTChips.h"      // NOLINT

#include <unistd.h>       // NOLINT
#include <utils/Log.h>    // NOLINT
#include <string.h>       // NOLINT
#include <fcntl.h>        // NOLINT

#define MAX_SOC_NAME_LENGTH     1024

static RTChipCapInfo sChipCapDefault = {
    .chipName       = "unknown",
    .chipType       = RK_CHIP_UNKOWN,
    .grallocVersion = 3,
    .reserved       = 0,
};

static RTChipCapInfo sChipCapInfos[] = {
    {
        .chipName       = "rk3288",
        .chipType       = RK_CHIP_3288,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3328",
        .chipType       = RK_CHIP_3328,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3399",
        .chipType       = RK_CHIP_3399,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3368",
        .chipType       = RK_CHIP_3368,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3326",
        .chipType       = RK_CHIP_3326,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "px30",
        .chipType       = RK_CHIP_3326,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3228A",
        .chipType       = RK_CHIP_3228A,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3228B",
        .chipType       = RK_CHIP_3228B,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3228H",
        .chipType       = RK_CHIP_3228H,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3229",
        .chipType       = RK_CHIP_3229,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "px30",
        .chipType       = RK_CHIP_3326,
        .grallocVersion = 4,
        .reserved       = 0,
    },

    {
        .chipName       = "rk3566",
        .chipType       = RK_CHIP_356X,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3567",
        .chipType       = RK_CHIP_356X,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3568",
        .chipType       = RK_CHIP_356X,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3528",
        .chipType       = RK_CHIP_3528,
        .grallocVersion = 3,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3588",
        .chipType       = RK_CHIP_3588,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3562",
        .chipType       = RK_CHIP_3562,
        .grallocVersion = 4,
        .reserved       = 0,
    },
    {
        .chipName       = "rk3576",
        .chipType       = RK_CHIP_3576,
        .grallocVersion = 4,
        .reserved       = 0,
    },
};

RTChipCapInfo* match(char *buf) {
    size_t size = sizeof(sChipCapInfos) / sizeof(sChipCapInfos[0]);

    for (int i = 0; i < size; i++) {
        if (strstr(buf, (char*)sChipCapInfos[i].chipName)) {
            return (RTChipCapInfo*)&sChipCapInfos[i];
        }
    }

    return NULL;
}

RTChipCapInfo* readDeviceTree() {
    int fd = open("/proc/device-tree/compatible", O_RDONLY);
    if (fd < 0) {
        ALOGE("open /proc/device-tree/compatible error");
        return NULL;
    }

    char name[MAX_SOC_NAME_LENGTH] = {0};
    char* ptr = NULL;
    RTChipCapInfo* infor = NULL;

    int length = read(fd, name, MAX_SOC_NAME_LENGTH - 1);
    if (length > 0) {
        /* replacing the termination character to space */
        for (ptr = name;; ptr = name) {
            ptr += strnlen(name, MAX_SOC_NAME_LENGTH);
            if (ptr >= name + length - 1)
                break;
            *ptr = ' ';
        }

        infor = match(name);
        if (infor == NULL) {
            ALOGD("devices tree can not found match chip name: %s", name);
        }
    }

    close(fd);

    return infor;
}

RTChipCapInfo* readCpuInforNode() {
    int fd = open("/proc/cpuinfo", O_RDONLY);
    if (fd < 0) {
        ALOGE("open /proc/cpuinfo error");
        return NULL;
    }

    char buffer[MAX_SOC_NAME_LENGTH] = {0};
    char name[128];
    char* ptr = NULL;
    RTChipCapInfo* infor = NULL;

    int length = read(fd, buffer, MAX_SOC_NAME_LENGTH - 1);
    if (length > 0) {
        ptr = strstr(buffer, "Hardware");
        if (ptr != NULL) {
            sscanf(ptr, "Hardware\t: Rockchip %s", name);

            infor = match(name);
            if (infor == NULL) {
                ALOGD("cpu node can not found match chip name: %s", name);
            }
        }
    }

    close(fd);

    return infor;
}

static RTChipCapInfo* getChipInfor() {
    RTChipCapInfo *infor = readDeviceTree();
    if (infor != NULL) {
        return infor;
    }

    infor = readCpuInforNode();
    if (infor != NULL) {
        return infor;
    }

    return NULL;
}

RTChipCapDef::RTChipCapDef() {
    mChipCapInfo = getChipInfor();
    if (mChipCapInfo == nullptr) {
        ALOGD("use default chip info");
        mChipCapInfo = &sChipCapDefault;
    }
}

const char* RTChipCapDef::getChipName() {
    return mChipCapInfo->chipName;
}

RTChipType RTChipCapDef::getChipType() {
    return mChipCapInfo->chipType;
}

uint32_t RTChipCapDef::getGrallocVersion() {
#if PLATFORM_VERSION >= 11
    return mChipCapInfo->grallocVersion;
#else
    return 3;
#endif
}

