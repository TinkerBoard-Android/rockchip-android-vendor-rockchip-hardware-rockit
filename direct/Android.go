package rockit

import (
        "android/soong/android"
        "android/soong/cc"
        "fmt"
        "strconv"
        "unsafe"
        "os"
        "path"
        "runtime"
        "strings"
)

func init() {
    fmt.Println("rockit want to conditional Compile")
    android.RegisterModuleType("cc_rockit", DefaultsFactory)
}

func DefaultsFactory() (android.Module) {
    module := cc.DefaultsFactory()
    android.AddLoadHook(module, Defaults)
    return module
}

func Defaults(ctx android.LoadHookContext) {
    platformVersion := ctx.AConfig().PlatformVersionName()
    platformVersionInt, err := strconv.Atoi(*(*string)(unsafe.Pointer(&platformVersion)))
    if err != nil {
        fmt.Printf("rockit cannot get platformVersion, %q could not be parsed as an integer\n", platformVersion)
        panic(1)
    }

    fmt.Printf("platformVersion android %q\n", platformVersion)

    type props struct {
        Srcs []string
        Cflags []string
        Shared_libs []string
        Include_dirs []string
        Header_libs []string
        Export_header_lib_headers []string
        Static_libs []string
    }

    p := &props{}
    p.Srcs = getSrcs(ctx, platformVersionInt)
    p.Cflags = getCflags(ctx, platformVersionInt)
    p.Shared_libs = getSharedLibs(ctx, platformVersionInt)
    p.Include_dirs = getIncludeDirs(ctx, platformVersionInt)
    p.Header_libs = getHeaders(ctx, platformVersionInt)
    p.Export_header_lib_headers = getExportHeaders(ctx, platformVersionInt)
    p.Static_libs = getStatic_libs(ctx, platformVersionInt)

    ctx.AppendProperties(p)
}

func getSrcs(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var src []string
    var version string
    version = ctx.Config().Getenv("TARGET_RK_GRALLOC_VERSION")

    if (version == "") {
        version = ctx.Config().VendorConfig("graphic_rockchip").String("gralloc_version")
    }
    if (version == "4") {
        src = append(src, "RTGralloc4.cpp")
    } else {
        src = append(src, "RTGrallocOrigin.cpp")
    }

    return src
}

func getCflags(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var cppflags []string
    var version string
    version = ctx.Config().Getenv("TARGET_RK_GRALLOC_VERSION")

    if (version == "") {
        version = ctx.Config().VendorConfig("graphic_rockchip").String("gralloc_version")
    }

    cppflags = append(cppflags, fmt.Sprintf("-DPLATFORM_VERSION=%d", platformVersionInt))
    cppflags = append(cppflags, fmt.Sprintf("-DGRALLOC_VERSION=%s", version))
    if (strings.EqualFold(ctx.Config().Getenv("BOARD_VENDOR_GPU_PLATFORM"), "midgard")) {
        cppflags = append(cppflags, "-DRK_NV12_10_TO_P010_BY_NEON=1")
    }

    return cppflags
}

func getSharedLibs(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var libs []string
    var version string
    version = ctx.Config().Getenv("TARGET_RK_GRALLOC_VERSION")

    if (version == "") {
        version = ctx.Config().VendorConfig("graphic_rockchip").String("gralloc_version")
    }
    if (version == "4") {
        libs = append(libs, "libhidlbase")
        libs = append(libs, "libgralloctypes")
        libs = append(libs, "android.hardware.graphics.mapper@4.0")
    }

    return libs
}

func getIncludeDirs(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var dirs []string

    return dirs
}

func getHeaders(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var headers []string

    currentDir := getCurrentAbsolutePath()
    sourceFile := currentDir
    if (platformVersionInt > 10 ) {
        sourceFile += "/include/RockitMetadataRetrieverComm.h"
    } else {
        sourceFile += "/include/RockitMetadataRetriever10.h"
    }
    destinationFile := currentDir + "/include/RockitMetadataRetriever.h"

    _, err := os.Lstat(destinationFile)
    if !os.IsNotExist(err) {
        os.Remove(destinationFile)
    }

    err = os.Symlink(sourceFile, destinationFile)
    if err != nil {
       fmt.Println("Link Error: ", err)
    }

    if (platformVersionInt >= 12 ) {
        headers = append(headers, "libhardware_rockchip_headers")
    }

    if (platformVersionInt >= 11 ) {
        headers = append(headers, "libmediametrics_headers")
    }

    return headers
}

func getExportHeaders(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var headers []string

    return headers
}

func getStatic_libs(ctx android.BaseContext, platformVersionInt int) ([]string) {
    var libs []string

    if (platformVersionInt >= 14 ) {
        libs = append(libs, "libstagefright_foundation")
    }

    return libs
}

func getCurrentAbsolutePath() string {
    var abPath string

    _, filename, _, ok := runtime.Caller(0)
    if ok {
        abPath = path.Dir(filename)
    }

    return abPath

}
