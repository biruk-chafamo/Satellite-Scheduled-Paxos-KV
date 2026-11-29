#include "paxos/proposer.h"

#include <gtest/gtest.h>

#include "paxos_harness.h"

namespace orbitkv {
namespace {

const Op kX = putOp(100, 1, "x");
const Op kY = putOp(101, 1, "y");

class ProposerTest : public ::testing::Test {
 protected:
  MajorityPolicy policy{Schedule::ring(10, 1000)};
};

TEST_F(ProposerTest, OneProposerDecidesItsOpInTwoRoundTrips) {
  PaxosHarness h(policy, 1);
  const auto p = h.propose(0, 0, kX);
  // Node 0's nearest majority is itself and both neighbours, 10 ms away.
  h.loop.runUntil(40);
  ASSERT_EQ(h.decisions.size(), 1u);
  EXPECT_EQ(h.decisions[0].op, kX);
  EXPECT_EQ(p->stats().prepares, 4);
  EXPECT_EQ(p->stats().accepts, 4);
  EXPECT_EQ(p->stats().unansweredWait, 0);
  EXPECT_EQ(p->ballot(), (Ballot{0, 0}));
}

TEST_F(ProposerTest, DuellingProposersAgree) {
  for (std::uint64_t seed = 0; seed < 50; ++seed) {
    PaxosHarness h(policy, seed);
    h.stopWhenKnown = true;
    h.propose(0, 0, kX);
    h.loop.runUntil(static_cast<Time>(seed % 40));
    h.propose(0, 1, kY);
    h.loop.runUntil(20000);
    // The lower ballot may be locked out for good, but the higher one always finishes.
    ASSERT_GE(h.decisions.size(), 1u) << "seed " << seed;
    for (const auto& d : h.decisions) EXPECT_EQ(d.op, h.decisions[0].op) << "seed " << seed;
  }
}

TEST_F(ProposerTest, AdoptsAnAlreadyAcceptedValue) {
  PaxosHarness h(policy, 1);
  h.propose(0, 0, kX);
  h.loop.runUntil(40);
  h.propose(0, 1, kY);
  h.loop.runUntil(1000);
  ASSERT_EQ(h.decisions.size(), 2u);
  EXPECT_EQ(h.decisions[1].proposer, 1);
  EXPECT_EQ(h.decisions[1].op, kX);
}

TEST_F(ProposerTest, AdoptsTheHighestBallotAmongSeveral) {
  EventLoop loop;
  ProposerState state;
  std::vector<Message> accepts;
  auto p =
      std::make_shared<Proposer>(3, 0, 3, putOp(102, 1, "mine"), policy, loop, state,
                                 Proposer::Callbacks{.send =
                                                         [&](NodeId, const Message& m) {
                                                           if (std::holds_alternative<Accept>(m))
                                                             accepts.push_back(m);
                                                         },
                                                     .onDecided = [](const Op&) {},
                                                     .mayRetry = {},
                                                     .onAbandoned = {}});
  p->start();
  p->onMessage(0, Promise{0, {3, 0}, AcceptedValue{{2, 0}, kY}});
  p->onMessage(1, Promise{0, {3, 0}, AcceptedValue{{1, 5}, kX}});
  p->onMessage(2, Promise{1, {3, 0}, {}});  // Wrong slot.
  p->onMessage(2, Promise{0, {2, 0}, {}});  // Old ballot.
  p->onMessage(1, Promise{0, {3, 0}, {}});  // Duplicate sender.
  EXPECT_TRUE(accepts.empty());
  p->onMessage(4, Promise{0, {3, 0}, {}});
  ASSERT_EQ(accepts.size(), 5u);
  EXPECT_EQ(accepts[0], Message(Accept{0, {3, 0}, kY}));
}

TEST_F(ProposerTest, WaitsForTheQuorumInsteadOfReplacingIt) {
  PaxosHarness h(policy, 1);
  for (NodeId id : {2, 3, 4}) h.net.crash(id);
  const auto p = h.propose(0, 0, kX);
  h.loop.runUntil(500);
  EXPECT_TRUE(h.decisions.empty());
  EXPECT_EQ(p->ballot(), (Ballot{0, 10}));  // One attempt per 50 ms timeout.
  EXPECT_EQ(p->stats().unansweredWait, 500);
  h.restart(3);
  h.loop.runUntil(1000);
  ASSERT_EQ(h.decisions.size(), 1u);
}

TEST_F(ProposerTest, AbandonsWhenRetriesAreNotAllowed) {
  EventLoop loop;
  ProposerState state;
  int abandoned = 0;
  auto p =
      std::make_shared<Proposer>(0, 0, 0, kX, policy, loop, state,
                                 Proposer::Callbacks{.send = [](NodeId, const Message&) {},
                                                     .onDecided = [](const Op&) { FAIL(); },
                                                     .mayRetry = [&] { return loop.now() < 100; },
                                                     .onAbandoned = [&] { ++abandoned; }});
  p->start();
  loop.runUntil(1000);
  EXPECT_EQ(abandoned, 1);
  EXPECT_EQ(p->ballot(), (Ballot{0, 1}));
}

TEST_F(ProposerTest, BallotsAreNotReusedAfterARestart) {
  PaxosHarness h(policy, 1);
  EXPECT_EQ(h.propose(0, 0, kX)->ballot(), (Ballot{0, 0}));
  h.crash(0);
  h.restart(0);
  EXPECT_EQ(h.propose(0, 0, kY)->ballot(), (Ballot{0, 1}));
}

TEST_F(ProposerTest, DecidesUnderMessageDrops) {
  for (std::uint64_t seed = 0; seed < 100; ++seed) {
    PaxosHarness h(policy, seed, {.baseDelay = 5, .perHopDelay = 5, .dropProbability = 0.3});
    h.stopWhenKnown = true;
    h.propose(0, 0, kX);
    h.propose(0, 1, kY);
    h.loop.runUntil(20000);
    ASSERT_GE(h.decisions.size(), 1u) << "seed " << seed;
    for (const auto& d : h.decisions) EXPECT_EQ(d.op, h.decisions[0].op) << "seed " << seed;
  }
}

}  // namespace
}  // namespace orbitkv
