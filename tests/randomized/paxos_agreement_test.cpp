#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "check/agreement.h"
#include "paxos/quorum.h"
#include "paxos_harness.h"
#include "sim/random.h"

namespace orbitkv {
namespace {

constexpr int kSeedsPerShard = 25;
constexpr int kShards = 16;
constexpr Slot kSlots = 8;
constexpr WindowId kWindows = 12;
constexpr Time kChaosEnds = 3000;

struct RunResult {
  AgreementMonitor monitor;
  std::set<std::string> proposed;
};

// Proposers of different windows compete for the same slots while messages are dropped, links
// flap and nodes crash. Late in the run everything heals.
RunResult runChaos(const QuorumPolicy& policy, std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  const NetworkConfig config{.baseDelay = uniformInt(rng, 1, 10),
                             .perHopDelay = uniformInt(rng, 0, 10),
                             .dropProbability = static_cast<double>(uniformInt(rng, 0, 30)) / 100};
  PaxosHarness h(policy, seed, config);
  RunResult result;

  for (Slot slot = 0; slot < kSlots; ++slot) {
    const auto rivals = uniformInt(rng, 1, 4);
    for (int r = 0; r < rivals; ++r) {
      const WindowId window = uniformInt(rng, 0, kWindows - 1);
      const Op op = putOp(kFirstClientId + r, slot, std::to_string(slot) + "/" + std::to_string(r));
      result.proposed.insert(op.value);
      h.loop.at(uniformInt(rng, 0, kChaosEnds),
                [&h, slot, window, op] { h.propose(slot, window, op); });
    }
  }
  for (int i = 0; i < 6; ++i) {
    const Time start = uniformInt(rng, 0, kChaosEnds);
    const Time end = start + uniformInt(rng, 10, 600);
    const auto a = static_cast<NodeId>(uniformInt(rng, 0, kNumNodes - 1));
    const auto b = static_cast<NodeId>((a + uniformInt(rng, 1, kNumNodes - 1)) % kNumNodes);
    if (i % 2 == 0) {
      h.loop.at(start, [&h, a] { h.crash(a); });
      h.loop.at(end, [&h, a] { h.restart(a); });
    } else {
      h.loop.at(start, [&h, a, b] { h.net.setLinkUp(a, b, false); });
      h.loop.at(end, [&h, a, b] { h.net.setLinkUp(a, b, true); });
    }
  }

  // After the chaos, one proposer in a higher window settles every slot.
  const Time healed = kChaosEnds + 700;
  for (Slot slot = 0; slot < kSlots; ++slot) {
    const Op op = putOp(kFirstClientId + 9, slot, "final/" + std::to_string(slot));
    result.proposed.insert(op.value);
    h.loop.at(healed, [&h, slot, op] { h.propose(slot, kWindows, op); });
  }
  h.loop.runUntil(healed + 5000);

  for (const auto& d : h.decisions) result.monitor.record(d.slot, d.op);
  // What the nodes stored has to match what the proposers decided.
  for (NodeId id = 0; id < kNumNodes; ++id) {
    EXPECT_EQ(h.log(id).size(), static_cast<std::size_t>(kSlots)) << "node " << id;
    for (const auto& [slot, op] : h.log(id)) result.monitor.record(slot, op);
  }
  return result;
}

struct NamedPolicy {
  const char* name;
  std::function<std::unique_ptr<QuorumPolicy>()> make;
};

void PrintTo(const NamedPolicy& policy, std::ostream* os) {
  *os << policy.name;
}

class PaxosAgreement : public ::testing::TestWithParam<std::tuple<NamedPolicy, int>> {};

TEST_P(PaxosAgreement, AtMostOneProposedOpPerSlot) {
  const auto& [named, shard] = GetParam();
  const std::unique_ptr<QuorumPolicy> policy = named.make();
  for (int i = 0; i < kSeedsPerShard; ++i) {
    const auto seed = static_cast<std::uint64_t>(shard * kSeedsPerShard + i);
    SCOPED_TRACE("policy " + policy->name() + " failing seed " + std::to_string(seed));
    const RunResult result = runChaos(*policy, seed);
    EXPECT_TRUE(result.monitor.divergentSlots().empty()) << "agreement violated";
    EXPECT_EQ(result.monitor.decided().size(), static_cast<std::size_t>(kSlots));
    for (const auto& [slot, ops] : result.monitor.decided()) {
      for (const Op& op : ops) {
        EXPECT_TRUE(result.proposed.contains(op.value)) << "nobody proposed " << op;
      }
    }
    if (HasFailure()) return;
  }
}

INSTANTIATE_TEST_SUITE_P(Seeds, PaxosAgreement,
                         ::testing::Combine(::testing::Values(NamedPolicy{
                                                "Majority",
                                                [] { return std::make_unique<MajorityPolicy>(); }}),
                                            ::testing::Range(0, kShards)),
                         [](const auto& info) {
                           return std::string(std::get<0>(info.param).name) + "_" +
                                  std::to_string(std::get<1>(info.param));
                         });

}  // namespace
}  // namespace orbitkv
