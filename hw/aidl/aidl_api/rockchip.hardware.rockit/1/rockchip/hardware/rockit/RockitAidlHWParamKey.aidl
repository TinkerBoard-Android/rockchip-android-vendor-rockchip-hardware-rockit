// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

@VintfStability
@Backing(type="int")
enum RockitAidlHWParamKey {
    HW_KEY_CODECID = 1,
    HW_KEY_WIDTH,
    HW_KEY_WIDTH_STRIDE,
    HW_KEY_HEIGHT,
    HW_KEY_HEIGHT_STRIDE,
    HW_KEY_FORMAT,
    HW_KEY_FASTMODE,
    HW_KEY_PRESENT_TIME_ORDER,
    HW_KEY_PTS,
    HW_KEY_DTS,
    HW_KEY_FLAGS,
    HW_KEY_TOKEN,
    HW_KEY_DATA_BUFFER,
    HW_KEY_FBC_OUTPUT,
    HW_KEY_BUF_HDL_IPC,
    HW_KEY_HDR_META_EN,
    HW_KEY_HDR_META_OFFSET,
    HW_KEY_HDR_META_SIZE,
    HW_KEY_SCALE_EN,
    HW_KEY_SCALE_Y_OFFSET,
    HW_KEY_SCALE_UV_OFFSET,
    HW_KEY_DEBUG = 0x88888888,
}
