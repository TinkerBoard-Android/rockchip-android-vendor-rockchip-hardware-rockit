// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

@VintfStability
@Backing(type="int")
enum RockitAidlHWQueryCmd {
    KEY_HW_QUERY_UNKNOWN = 0,
    KEY_HW_QUERY_WIDTH_STRIDE,
    KEY_HW_QUERY_HEIGHT_STRIDE,
    KEY_HW_QUERY_UNUSED_BUFFER_COUNTER,
    KEY_HW_QUERY_BUF_HDL_IPC,
    KEY_HW_QUERY_SCALE_THUMB_INFO,
    KEY_HW_QUERY_MAX,
}
