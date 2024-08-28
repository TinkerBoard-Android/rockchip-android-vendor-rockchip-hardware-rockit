// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;
import rockchip.hardware.rockit.RockitAidlHWParamPairs;
import android.hardware.common.NativeHandle;

@VintfStability
parcelable RockitAidlHWBuffer {
    int bufferType;
    int bufferId;
    int bufferFd;
    NativeHandle bufferHandle;
    int size;
    int length;
    RockitAidlHWParamPairs pair;
}