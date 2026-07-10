/******************************************************************************
This source code is licensed under the MIT license found in the
LICENSE file in the root directory of this source tree.
*******************************************************************************/

#include "congestion_aware/HeteroSwitch.h"
#include <cassert>

using namespace NetworkAnalyticalCongestionAware;

HeteroSwitch::HeteroSwitch(const int npus_count,
                           const std::vector<Bandwidth> bandwidth_per_device,
                           const Latency latency) noexcept
    // The per-dim scalar bandwidth reported by BasicTopology is only a
    // heuristic input (OfflineGreedy dim ordering); actual timing rides on
    // the per-device Links created below. Use device 0's bandwidth as the
    // representative. (Caller guarantees npus_count > 0 and a matching size.)
    : BasicTopology(npus_count, npus_count + 1, bandwidth_per_device[0], latency) {
    // e.g., if npus_count=8, then
    // there are total 9 devices, where ordinary npus are 0-7, and switch is 8
    assert(npus_count > 0);
    assert(static_cast<int>(bandwidth_per_device.size()) == npus_count);
    assert(latency >= 0);

    // set switch id (identical convention to stock Switch)
    switch_id = npus_count;

    // connect each npu to the switch with its OWN link bandwidth; bidirectional
    for (auto i = 0; i < npus_count; i++) {
        assert(bandwidth_per_device[i] > 0);
        connect(i, switch_id, bandwidth_per_device[i], latency, true);
    }
}

Route HeteroSwitch::route(const DeviceId src, const DeviceId dest) const noexcept {
    // assert npus are in valid range
    assert(0 <= src && src < npus_count);
    assert(0 <= dest && dest < npus_count);

    // construct route
    // start at source, and go to switch, then go to destination
    auto route = Route();
    route.push_back(devices[src]);
    route.push_back(devices[switch_id]);
    route.push_back(devices[dest]);

    return route;
}
