/*
 * Copyright (c) 2020 Rockchip Electronics Co., Ltd
 */
#include "RockitHwMpi.h"
#include <utils/Log.h>
#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using aidl::rockchip::hardware::rockit::impl::RockitHwMpi;

int main() {
    //ABinderProcess_setThreadPoolMaxThreadCount(0);
    //ABinderProcess_startThreadPool();
    std::shared_ptr<RockitHwMpi> vib = ndk::SharedRefBase::make<RockitHwMpi>();

    const std::string instance = std::string() + RockitHwMpi::descriptor + "/default";
    binder_status_t status = AServiceManager_registerLazyService(vib->asBinder().get(), instance.c_str());
    CHECK(status == STATUS_OK)
        << "Failed to add VendorStorage AIDL, status = " << status;

    ABinderProcess_joinThreadPool();
    return -1;  // should not reach
}
