// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

@VintfStability
@Backing(type="int")
enum RockitAidlHWType {
    HW_DECODER_MPI = 1,
    HW_DECODER_VPUAPI = 2,
    HW_ENCODER_MPI = 3,
    HW_ENCODER_VPUAPI = 4,
    HW_IEP = 5,
    HW_RGA = 6,
    HW_ISP = 7,
}
