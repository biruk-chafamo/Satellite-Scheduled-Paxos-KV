#include "check/overlap.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "kv/cluster.h"
#include "policies.h"

namespace orbitkv {
namespace {

// The definition, written out: all pairs of ballots, all pairs of sets.
bool overlapsByDefinition(const QuorumPolicy& policy, int attempts) {
  for (WindowId w = 0; w < policy.numWindows(); ++w) {
    for (int a = 0; a < attempts; ++a) {
      for (WindowId w2 = 0; w2 <= w; ++w2) {
        for (int a2 = 0; a2 < (w2 == w ? a : attempts); ++a2) {
          for (std::uint32_t p = 0; p < kNumNodeSets; ++p) {
            for (std::uint32_t q = 0; q < kNumNodeSets; ++q) {
              const NodeSet prepare = NodeSet::fromBits(p), accept = NodeSet::fromBits(q);
              if (policy.isPrepareQuorum({w, a}, prepare) &&
                  policy.isAcceptQuorum({w2, a2}, accept) && !prepare.intersects(accept)) {
                return false;
              }
            }
          }
        }
      }
    }
  }
  return true;
}

class SafePolicies : public ::testing::TestWithParam<NamedPolicy> {};

TEST_P(SafePolicies, PassTheVerifier) {
  const auto policy = GetParam().make(Schedule::ring(30, 1000));
  const auto violation = findOverlapViolation(*policy);
  EXPECT_FALSE(violation) << *violation;
  EXPECT_NO_THROW(requireOverlap(*policy));
}

TEST_P(SafePolicies, AgreeWithTheDefinition) {
  EXPECT_TRUE(overlapsByDefinition(*GetParam().make(Schedule::ring(8, 1000)), 2));
}

INSTANTIATE_TEST_SUITE_P(All, SafePolicies, safePolicies(),
                         [](const auto& info) { return info.param.name; });

// Accepts at the scheduled pair but skips the owner's predecessor when preparing.
class MissingPredecessor : public ScheduledPolicy {
 public:
  using ScheduledPolicy::ScheduledPolicy;
  std::string name() const override { return "missing-predecessor"; }
  bool isPrepareQuorum(Ballot b, NodeSet promised) const override {
    return promised.includes({proposer(b), (proposer(b) + 2) % kNumNodes});
  }
};

// Safe across windows but not between two attempts in the same window.
class ForgetsOwnWindow : public QuorumPolicy {
 public:
  using QuorumPolicy::QuorumPolicy;
  std::string name() const override { return "forgets-own-window"; }
  bool isPrepareQuorum(Ballot, NodeSet s) const override { return s.includes({0}); }
  bool isAcceptQuorum(Ballot, NodeSet s) const override { return s.includes({1}); }
  NodeSet acceptTargets(Ballot) const override { return {1}; }
};

TEST(OverlapVerifier, RejectsQuorumsThatMissAnEarlierPair) {
  const MissingPredecessor policy(Schedule::ring(10, 1000));
  const auto violation = findOverlapViolation(policy);
  ASSERT_TRUE(violation);
  EXPECT_LT(violation->earlier, violation->later);
  EXPECT_FALSE(violation->prepare.intersects(violation->accept));
  EXPECT_TRUE(policy.isPrepareQuorum(violation->later, violation->prepare));
  EXPECT_TRUE(policy.isAcceptQuorum(violation->earlier, violation->accept));
  EXPECT_FALSE(overlapsByDefinition(policy, 2));
}

TEST(OverlapVerifier, RejectsTheUnsafeFallback) {
  const UnsafeFallbackPolicy policy(Schedule::ring(10, 1000));
  const auto violation = findOverlapViolation(policy);
  ASSERT_TRUE(violation);
  EXPECT_EQ(violation->prepare, (NodeSet{2, 3, 4}));
  EXPECT_EQ(violation->accept, (NodeSet{0, 1}));
  EXPECT_THROW(requireOverlap(policy), UnsafePolicyError);
}

TEST(OverlapVerifier, ComparesAttemptsWithinOneWindow) {
  const ForgetsOwnWindow policy(Schedule::ring(1, 1000));
  const auto violation = findOverlapViolation(policy);
  ASSERT_TRUE(violation);
  EXPECT_EQ(violation->earlier, (Ballot{0, 0}));
  EXPECT_EQ(violation->later, (Ballot{0, 1}));
}

TEST(OverlapVerifier, ReplicasRefuseToStartWithAnUnsafePolicy) {
  const Schedule schedule = Schedule::ring(10, 1000);
  try {
    Cluster cluster(schedule, std::make_shared<MissingPredecessor>(schedule));
    FAIL() << "started with an unsafe policy";
  } catch (const UnsafePolicyError& e) {
    EXPECT_NE(std::string(e.what()).find("missing-predecessor"), std::string::npos) << e.what();
  }
}

}  // namespace
}  // namespace orbitkv
