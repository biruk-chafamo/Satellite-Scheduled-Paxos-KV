#include "paxos/learner.h"

#include <gtest/gtest.h>

#include <vector>

#include "paxos_harness.h"

namespace orbitkv {
namespace {

TEST(Learner, TracksTheFirstUnknownSlotAcrossGaps) {
  EventLoop loop;
  DecidedLog log;
  Learner learner(0, log, loop, [](NodeId, const Message&) {});
  EXPECT_EQ(learner.firstUnknown(), 0);
  EXPECT_TRUE(learner.record(2, putOp(100, 3, "c")));
  EXPECT_TRUE(learner.record(0, putOp(100, 1, "a")));
  EXPECT_EQ(learner.firstUnknown(), 1);
  EXPECT_TRUE(learner.record(1, putOp(100, 2, "b")));
  EXPECT_EQ(learner.firstUnknown(), 3);
}

TEST(Learner, FirstDecisionIsFinal) {
  EventLoop loop;
  DecidedLog log;
  Learner learner(0, log, loop, [](NodeId, const Message&) {});
  EXPECT_TRUE(learner.record(0, putOp(100, 1, "a")));
  EXPECT_FALSE(learner.record(0, putOp(101, 1, "b")));
  EXPECT_EQ(log.at(0).value, "a");
}

TEST(Learner, AnswersCatchUpInBatches) {
  EventLoop loop;
  DecidedLog log;
  std::vector<Message> sent;
  Learner learner(0, log, loop, [&](NodeId, const Message& m) { sent.push_back(m); },
                  {.catchUpInterval = 100, .catchUpBatch = 2});
  for (Slot s = 0; s < 5; ++s) learner.record(s, putOp(100, s, "v"));
  learner.onCatchUp(1, {1});
  EXPECT_EQ(sent, (std::vector<Message>{Decided{1, log.at(1)}, Decided{2, log.at(2)}}));
  sent.clear();
  learner.onCatchUp(1, {5});
  EXPECT_TRUE(sent.empty());
}

TEST(LearnerCluster, AllLiveNodesLearnTheSameOp) {
  const MajorityPolicy policy(Schedule::ring(10, 1000));
  PaxosHarness h(policy, 1);
  h.propose(0, 0, putOp(100, 1, "x"));
  h.loop.runUntil(60);  // Broadcast alone, before any catch-up round.
  for (NodeId id = 0; id < kNumNodes; ++id) {
    ASSERT_TRUE(h.log(id).contains(0)) << "node " << id;
    EXPECT_EQ(h.log(id).at(0).value, "x");
  }
}

TEST(LearnerCluster, RestartedNodeFillsGaps) {
  const MajorityPolicy policy(Schedule::ring(10, 1000));
  PaxosHarness h(policy, 1);
  const auto decide = [&](Slot slot) {
    h.propose(slot, 0, putOp(100, slot, std::to_string(slot)));
    h.loop.runUntil(h.loop.now() + 100);
  };
  decide(0);
  h.crash(3);
  for (Slot s = 1; s < 50; ++s) decide(s);
  EXPECT_EQ(h.log(3).size(), 1u);
  h.restart(3);
  h.loop.runUntil(h.loop.now() + 500);
  EXPECT_EQ(h.log(3).size(), 50u);
  EXPECT_EQ(h.log(3), h.log(0));
}

TEST(LearnerCluster, LostBroadcastsAreRecoveredUnderDrops) {
  const MajorityPolicy policy(Schedule::ring(10, 1000));
  for (std::uint64_t seed = 0; seed < 20; ++seed) {
    PaxosHarness h(policy, seed, {.baseDelay = 5, .perHopDelay = 5, .dropProbability = 0.4});
    for (Slot s = 0; s < 10; ++s) h.propose(s, s % 5, putOp(100, s, "v"));
    h.loop.runUntil(20000);
    for (NodeId id = 0; id < kNumNodes; ++id) {
      EXPECT_EQ(h.log(id).size(), 10u) << "seed " << seed << " node " << id;
      EXPECT_EQ(h.log(id), h.log(0)) << "seed " << seed;
    }
  }
}

}  // namespace
}  // namespace orbitkv
