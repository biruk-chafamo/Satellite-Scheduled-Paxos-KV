#include <gtest/gtest.h>

#include "paxos/quorum.h"

namespace orbitkv {
namespace {

struct Expected {
  NodeSet prepare;
  NodeSet accept;
};

// Worked out by hand for owners 0, 1, 2, 3, 4, 0, ...
//   window 0: no earlier pairs, so the owner alone is enough.
//   window 1: {0,1} already contains the owner.
//   window 2: 2 covers {1,2}; {0,1} needs 0 or 1, and 1 is nearer.
//   window 3: 3 covers {2,3}; 1 covers both {0,1} and {1,2}.
//   window 4: 4 covers {3,4}; {0,1}, {1,2}, {2,3} need two more, and 3 with 1 is {s-1, s+2}.
//   window 5 on: all five pairs have been used, so {s, s-1, s+2}.
const Expected kRing[] = {
    {{0}, {0, 1}},       {{1}, {1, 2}},       {{2, 1}, {2, 3}},    {{3, 1}, {3, 4}},
    {{4, 3, 1}, {4, 0}}, {{0, 4, 2}, {0, 1}}, {{1, 0, 3}, {1, 2}}, {{2, 1, 4}, {2, 3}},
    {{3, 2, 0}, {3, 4}}, {{4, 3, 1}, {4, 0}},
};

TEST(ScheduledPolicy, MatchesHandComputedQuorumsForWindows0To9) {
  const ScheduledPolicy policy(Schedule::ring(10, 1000));
  for (WindowId w = 0; w < 10; ++w) {
    EXPECT_EQ(policy.prepareQuorum(w), kRing[w].prepare) << "window " << w;
    EXPECT_EQ(policy.acceptQuorum(w), kRing[w].accept) << "window " << w;
    EXPECT_EQ(policy.acceptTargets({w, 3}), kRing[w].accept) << "window " << w;
  }
}

TEST(ScheduledPolicy, SteadyStateFormula) {
  const ScheduledPolicy policy(Schedule::ring(40, 1000));
  for (WindowId w = 5; w < 40; ++w) {
    const auto s = static_cast<NodeId>(w % 5);
    EXPECT_EQ(policy.prepareQuorum(w), (NodeSet{s, (s + 4) % 5, (s + 2) % 5}));
  }
}

TEST(ScheduledPolicy, EveryListedMemberIsRequired) {
  const ScheduledPolicy policy(Schedule::ring(10, 1000));
  for (WindowId w = 0; w < 10; ++w) {
    for (std::uint32_t bits = 0; bits < kNumNodeSets; ++bits) {
      const NodeSet set = NodeSet::fromBits(bits);
      EXPECT_EQ(policy.isPrepareQuorum({w, 0}, set), set.includes(kRing[w].prepare));
      EXPECT_EQ(policy.isAcceptQuorum({w, 1}, set), set.includes(kRing[w].accept));
    }
  }
}

TEST(ScheduledPolicy, FollowsSchedulesThatDoNotRotate) {
  // Owners 3, 3, 0, 3: only the pairs {3,4} and {0,1} are ever used.
  const ScheduledPolicy policy(
      Schedule::parse("window 3 0 10\nwindow 3 10 20\nwindow 0 20 30\nwindow 3 30 40\n"));
  EXPECT_EQ(policy.prepareQuorum(0), (NodeSet{3}));
  EXPECT_EQ(policy.prepareQuorum(1), (NodeSet{3}));
  EXPECT_EQ(policy.prepareQuorum(2), (NodeSet{0, 4}));  // 4 is nearer to 0 than 3 is.
  EXPECT_EQ(policy.prepareQuorum(3), (NodeSet{3, 1}));  // 0 and 1 are both two hops from 3.
}

}  // namespace
}  // namespace orbitkv
