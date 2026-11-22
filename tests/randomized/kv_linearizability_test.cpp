#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <tuple>

#include "check/history.h"
#include "check/linearizability.h"
#include "kv/cluster.h"
#include "kv/workload.h"
#include "sim/random.h"

namespace orbitkv {
namespace {

constexpr int kSeedsPerShard = 15;
constexpr int kShards = 16;

struct NamedPolicy {
  const char* name;
  std::function<std::shared_ptr<const QuorumPolicy>(const Schedule&)> make;
};

void PrintTo(const NamedPolicy& policy, std::ostream* os) {
  *os << policy.name;
}

class KvLinearizability : public ::testing::TestWithParam<std::tuple<NamedPolicy, int>> {};

// Clients run through drops, outages, skewed clocks and crashes. The faults stop a third of the way
// through the schedule, so every client can finish; then the whole history is checked.
TEST_P(KvLinearizability, HistoriesAreLinearizable) {
  const auto& [named, shard] = GetParam();
  for (int i = 0; i < kSeedsPerShard; ++i) {
    const auto seed = static_cast<std::uint64_t>(shard * kSeedsPerShard + i);
    std::mt19937_64 rng(seed);
    const Schedule schedule = Schedule::ring(60, uniformInt(rng, 200, 800));
    const Time faultsEnd = schedule.end() / 3;
    const Time window = schedule.windows()[0].end;

    ClusterConfig config;
    config.seed = seed;
    config.network.dropProbability = static_cast<double>(uniformInt(rng, 0, 15)) / 100;
    config.faults = randomFaultPlan(
        schedule,
        {.rate = 0.3, .maxSkew = window / 2, .maxLateStart = window / 2, .maxOutage = 2 * window},
        rng);
    std::erase_if(config.faults.extraOutages, [&](const Outage& o) { return o.end > faultsEnd; });

    const std::shared_ptr<const QuorumPolicy> policy = named.make(schedule);
    SCOPED_TRACE("policy " + policy->name() + " failing seed " + std::to_string(seed));
    Cluster cluster(schedule, policy, config);
    for (int crashes = 0; crashes < 4; ++crashes) {
      const auto node = static_cast<NodeId>(uniformInt(rng, 0, kNumNodes - 1));
      const Time start = uniformInt(rng, 0, faultsEnd - 1);
      cluster.loop().at(start, [&cluster, node] { cluster.crash(node); });
      cluster.loop().at(uniformInt(rng, start + 1, faultsEnd),
                        [&cluster, node] { cluster.restart(node); });
    }

    History history;
    Workload workload(cluster,
                      {.clients = 4, .opsPerClient = 12, .keys = 2, .maxThinkTime = faultsEnd / 12},
                      history.observer(cluster.loop()));
    cluster.loop().runUntil(schedule.end());

    EXPECT_TRUE(workload.finished()) << workload.completed() << " ops completed";
    EXPECT_TRUE(cluster.monitor().divergentSlots().empty()) << "agreement violated";
    const auto result = checkLinearizability(history.operations());
    EXPECT_TRUE(result.ok) << result;
    for (NodeId id = 1; id < kNumNodes; ++id) EXPECT_EQ(cluster.log(id), cluster.log(0));
    if (HasFailure()) return;
  }
}

INSTANTIATE_TEST_SUITE_P(Seeds, KvLinearizability,
                         ::testing::Combine(::testing::Values(NamedPolicy{
                                                "Majority",
                                                [](const Schedule&) {
                                                  return std::make_shared<MajorityPolicy>();
                                                }}),
                                            ::testing::Range(0, kShards)),
                         [](const auto& info) {
                           return std::string(std::get<0>(info.param).name) + "_" +
                                  std::to_string(std::get<1>(info.param));
                         });

}  // namespace
}  // namespace orbitkv
