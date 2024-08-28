// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

@VintfStability
@Backing(type="int")
enum RockitAidlHWCtrCmd {
    HW_CMD_BUFFER_GROUP_CLEAR = 1,
    HW_CMD_BUFFER_READY,
    HW_CMD_BUFFER_DATA_CLEAR,
    HW_CMD_SCALE_EN,
}
