// The schedule is a prediction. These runs make it wrong as often as possible (skewed clocks,
// owners that start late, outages nobody planned) and check that only speed suffers.

#include <gtest/gtest.h>

#include <iostream>
#include <memory>
#include <string>

#include "check/history.h"
#include "check/linearizability.h"
#include "kv/cluster.h"
#include "kv/workload.h"
#include "sim/random.h"

namespace orbitkv {
namespace {

constexpr int kSeedsPerShard = 20;
constexpr int kShards = 16;
constexpr Time kWindow = 500;

struct Outcome {
  std::size_t divergentSlots;
  LinearizabilityResult linearizability;
  int completed;
};

template <class Policy>
Outcome runWithScheduleErrors(std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  const Schedule schedule = Schedule::ring(40, kWindow);
  ClusterConfig config;
  config.seed = seed;
  config.replica.allowUnsafePolicy = true;
  config.faults = randomFaultPlan(
      schedule,
      {.rate = 0.6, .maxSkew = kWindow, .maxLateStart = kWindow, .maxOutage = 3 * kWindow}, rng);
  Cluster cluster(schedule, std::make_shared<Policy>(schedule), config);
  History history;
  Workload workload(cluster, {.clients = 4, .opsPerClient = 30, .keys = 3, .maxThinkTime = 200},
                    history.observer(cluster.loop()));
  while (!workload.finished() && cluster.loop().now() < schedule.end()) {
    cluster.loop().runUntil(cluster.loop().now() + kWindow);
  }
  return {cluster.monitor().divergentSlots().size(), checkLinearizability(history.operations()),
          workload.completed()};
}

class ScheduleErrors : public ::testing::TestWithParam<int> {};

TEST_P(ScheduleErrors, ScheduledPolicyStaysCorrect) {
  int completed = 0;
  for (int i = 0; i < kSeedsPerShard; ++i) {
    const auto seed = static_cast<std::uint64_t>(GetParam() * kSeedsPerShard + i);
    const Outcome outcome = runWithScheduleErrors<ScheduledPolicy>(seed);
    ASSERT_EQ(outcome.divergentSlots, 0u) << "failing seed " << seed;
    ASSERT_TRUE(outcome.linearizability.ok) << "failing seed " << seed << "\n"
                                            << outcome.linearizability;
    completed += outcome.completed;
  }
  // Guards against passing because nothing ever happened.
  EXPECT_GT(completed, kSeedsPerShard * 30);
}

INSTANTIATE_TEST_SUITE_P(Seeds, ScheduleErrors, ::testing::Range(0, kShards));

// The same errors do break the unsafe policy, so the suite above is able to find violations.
TEST(ScheduleErrorsFindBugs, UnsafeFallbackDiverges) {
  std::size_t divergent = 0;
  int notLinearizable = 0;
  for (std::uint64_t seed = 0; seed < 80; ++seed) {
    const Outcome outcome = runWithScheduleErrors<UnsafeFallbackPolicy>(seed);
    divergent += outcome.divergentSlots;
    notLinearizable += !outcome.linearizability.ok;
  }
  std::cout << "unsafe fallback over 80 seeds: " << divergent << " divergent slots, "
            << notLinearizable << " runs not linearizable\n";
  EXPECT_GT(divergent, 0u);
  EXPECT_GT(notLinearizable, 0);
}

}  // namespace
}  // namespace orbitkv
