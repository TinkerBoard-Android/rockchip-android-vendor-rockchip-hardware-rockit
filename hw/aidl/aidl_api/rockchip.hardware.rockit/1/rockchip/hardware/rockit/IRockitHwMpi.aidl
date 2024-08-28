// FIXME: license file, or use the -l option to generate the files with the header.

package rockchip.hardware.rockit;

import rockchip.hardware.rockit.RockitAidlHWBuffer;
import rockchip.hardware.rockit.RockitAidlHWBufferList;
import rockchip.hardware.rockit.RockitAidlHWParamPairs;
import rockchip.hardware.rockit.RockitAidlHWType;

/**
 * Entry point for Rockit HAL.
 */
@VintfStability
interface IRockitHwMpi {
    int commitBuffer(in RockitAidlHWBuffer buffer);
    int control(in int cmd, in RockitAidlHWParamPairs param);
    int dequeue(out RockitAidlHWBuffer buffer);
    int enqueue(in RockitAidlHWBuffer buffer);
    int flush();
    int giveBackBuffer(in RockitAidlHWBuffer buffer);
    int init(in RockitAidlHWParamPairs pair);
    int process(in RockitAidlHWBufferList list);
    int query(in int cmd, out RockitAidlHWParamPairs pair);
    int reset();
    int release();
}