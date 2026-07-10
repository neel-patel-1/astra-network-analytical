/******************************************************************************
This source code is licensed under the MIT license found in the
LICENSE file in the root directory of this source tree.
*******************************************************************************/

#include "common/EventQueue.h"
#include "common/NetworkParser.h"
#include "common/Type.h"
#include "congestion_aware/Chunk.h"
#include "congestion_aware/Helper.h"
#include "congestion_aware/Topology.h"
#include <gtest/gtest.h>
#include <memory>
#include <utility>
#include <vector>

using namespace NetworkAnalytical;
using namespace NetworkAnalyticalCongestionAware;

namespace {

// Chunk size mirrors test_congestion_aware.cpp so expected values are
// reproducible against that suite's magic numbers.
constexpr ChunkSize kChunkSize = 1'048'576;  // 1 MB

void noop_callback(void* const /*arg*/) {}

/// A single chunk flow: (src NPU, dest NPU).
using Flow = std::pair<int, int>;

/**
 * Build the topology described by `yml`, send one `kChunkSize` chunk for each
 * (src, dest) flow, drain the event queue, and return the final simulated time.
 *
 * Each call uses a freshly-constructed EventQueue (installed via
 * Topology::set_event_queue), so successive runs are fully independent -- this
 * lets one test compare two topologies back-to-back.
 */
EventTime run_flows(const std::string& yml, const std::vector<Flow>& flows) {
    // fresh event queue for this run
    auto event_queue = std::make_shared<EventQueue>();
    Topology::set_event_queue(event_queue);

    // build topology from the yml
    const auto network_parser = NetworkParser(yml);
    const auto topology = construct_topology(network_parser);

    // issue every flow as a single chunk
    for (const auto& flow : flows) {
        auto route = topology->route(flow.first, flow.second);
        auto chunk = std::make_unique<Chunk>(kChunkSize, route, noop_callback, nullptr);
        topology->send(std::move(chunk));
    }

    // run simulation to completion
    while (!event_queue->finished()) {
        event_queue->proceed();
    }

    return event_queue->get_current_time();
}

/// Every ordered (i, j) pair with i != j: a full all-to-all over `npus` NPUs.
std::vector<Flow> all_to_all(const int npus) {
    auto flows = std::vector<Flow>();
    for (auto i = 0; i < npus; i++) {
        for (auto j = 0; j < npus; j++) {
            if (i != j) {
                flows.emplace_back(i, j);
            }
        }
    }
    return flows;
}

}  // namespace

class TestNetworkAnalyticalHeteroSwitch : public ::testing::Test {};

/**
 * Regression / "unmodified behaviour preserved" guarantee:
 * a HeteroSwitch whose per-device bandwidths are all equal (50 GB/s) must
 * produce the EXACT same collective time as the stock Switch at 50 GB/s.
 */
TEST_F(TestNetworkAnalyticalHeteroSwitch, HeteroSwitchUniformEqualsStock) {
    // single chunk 1 -> 4 (identical to the stock Switch test)
    const auto stock_single = run_flows("../../input/Switch.yml", {{1, 4}});
    const auto hetero_single = run_flows("../../input/HeteroSwitchUniform.yml", {{1, 4}});

    // stock value is the one asserted by test_congestion_aware.cpp's Switch test
    EXPECT_EQ(stock_single, 40'062);
    // the uniform HeteroSwitch reproduces it exactly
    EXPECT_EQ(hetero_single, stock_single);

    // stronger check: a full all-to-all (exercises FIFO queueing on the shared
    // switch links) must also be byte-identical between the two fabrics.
    const auto stock_ata = run_flows("../../input/Switch.yml", all_to_all(16));
    const auto hetero_ata = run_flows("../../input/HeteroSwitchUniform.yml", all_to_all(16));
    EXPECT_EQ(hetero_ata, stock_ata);
}

/**
 * Incast: three fast senders (100 GB/s, devices 1-3) each send one 1 MB chunk
 * to a single slow receiver (10 GB/s, device 0). The three chunks share the one
 * switch->0 ingress link and serialize on it.
 *
 * First-principles derivation (chunk = 2^20 B, latency = 500 ns;
 *   serialization for bw B GB/s = 2^20 / (B * 2^30 / 1e9) = 1e9 / (1024*B) ns):
 *   fast (100): ser = floor(9765.625) = 9765, comm = floor(500+9765.625) = 10265
 *   slow  (10): ser = floor(97656.25) = 97656, comm = floor(500+97656.25) = 98156
 *   - t=0: all 3 chunks leave on their own (uncontended) fast egress links,
 *          each arriving at the switch at comm_fast = 10265.
 *   - switch->0 (slow) serves them FIFO:
 *       chunk A: dest @ 10265 + 98156 = 108421 (link busy until 10265+97656=107921)
 *       chunk B: starts 107921, dest @ 107921 + 98156 = 206077 (link free 205577)
 *       chunk C: starts 205577, dest @ 205577 + 98156 = 303733
 *   Final simulated time = 303733.
 */
TEST_F(TestNetworkAnalyticalHeteroSwitch, HeteroSwitchIncast) {
    const auto simulation_time = run_flows("../../input/HeteroSwitchIncast.yml", {{1, 0}, {2, 0}, {3, 0}});
    EXPECT_EQ(simulation_time, 303'733);
}

/**
 * Mixed all-to-all over [fast, fast, slow, slow] = [100, 100, 10, 10] GB/s.
 * The property locked in: the slow devices' links bound the collective --
 * bandwidth is a per-device cap, it does not pool.
 *
 * First-principles derivation (same ser/comm constants as above):
 *   The last flows to finish are the 3rd chunk into each slow device (2 and 3).
 *   Slow device 3 sends its 3rd chunk (3->2) only after serializing its first
 *   two on its slow egress link: it leaves at 2*ser_slow = 195312 and reaches
 *   the switch at 195312 + comm_slow = 293468. Its slow switch->2 ingress link
 *   is idle by then, so it lands at 293468 + comm_slow = 391624. By symmetry the
 *   3rd chunk into device 3 (2->3) also lands at 391624.
 *   Flows between the two fast devices finish by ~20530, far earlier, so the
 *   slow links dominate.
 *   Final simulated time = 391624.
 */
TEST_F(TestNetworkAnalyticalHeteroSwitch, HeteroSwitchMixedAllToAll) {
    const auto simulation_time = run_flows("../../input/HeteroSwitchMixed.yml", all_to_all(4));
    EXPECT_EQ(simulation_time, 391'624);
}
