// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

@VintfStability
@Backing(type="int")
enum RockitAidlHWBufferFlags {
    HW_FLAGS_EOS = 1 << 0,
    HW_FLAGS_ERROR_INFOR = 1 << 1,
    HW_FLAGS_INFOR_CHANGE = 1 << 2,
    HW_FLAGS_I4O2 = 1 << 3,
    HW_FLAGS_EXTRA_DATAS = 1 << 4,
}
