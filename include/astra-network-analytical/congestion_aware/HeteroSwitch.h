/******************************************************************************
This source code is licensed under the MIT license found in the
LICENSE file in the root directory of this source tree.
*******************************************************************************/

#pragma once

#include "common/Type.h"
#include "congestion_aware/BasicTopology.h"
#include <cassert>
#include <vector>

using namespace NetworkAnalytical;

namespace NetworkAnalyticalCongestionAware {

/**
 * Implements a switch topology with per-device link bandwidth.
 *
 * HeteroSwitch is identical to Switch in structure (a single switch node
 * connecting every NPU, switch_id = npus_count), but each NPU<->switch link
 * carries its OWN bandwidth taken from `bandwidth_per_device[i]` instead of a
 * single shared scalar. This lets pools of devices with different scale-up
 * bandwidth (e.g. b200 vs d-Matrix vs PIM) coexist on one fabric: every
 * device injects/drains at its own link rate (`gamma_P / n_P`), while the
 * aggregate switch bandwidth emerges as the sum of the individual links.
 *
 * A slower ingress link naturally serializes its inbound flows (incast),
 * because each Link serves chunks at chunk_size/bandwidth with FIFO queueing.
 *
 * When every entry of bandwidth_per_device is equal, HeteroSwitch is
 * behaviourally identical to the stock Switch constructed with that scalar.
 */
class HeteroSwitch final : public BasicTopology {
  public:
    /**
     * Constructor.
     *
     * @param npus_count number of npus connected to the switch
     * @param bandwidth_per_device per-device link bandwidth
     *        (bandwidth_per_device[i] is the bandwidth of NPU i's link);
     *        its size must equal npus_count
     * @param latency latency of link
     */
    HeteroSwitch(int npus_count, std::vector<Bandwidth> bandwidth_per_device, Latency latency) noexcept;

    /**
     * Implementation of route function in Topology.
     */
    [[nodiscard]] Route route(DeviceId src, DeviceId dest) const noexcept override;

  private:
    /// node_id of the switch node
    DeviceId switch_id;
};

}  // namespace NetworkAnalyticalCongestionAware
