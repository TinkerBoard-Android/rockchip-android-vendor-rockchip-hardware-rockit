// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

import rockchip.hardware.rockit.RockitAidlHWBuffer;

@VintfStability
parcelable RockitAidlHWBufferList {
    int size;
    RockitAidlHWBuffer[] bufferList;
}