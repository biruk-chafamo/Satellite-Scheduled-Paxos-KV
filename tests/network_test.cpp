#include "sim/network.h"

#include <gtest/gtest.h>

#include <vector>

namespace orbitkv {
namespace {

struct Arrival {
  Time time;
  NodeId from;
  NodeId to;
  friend bool operator==(const Arrival&, const Arrival&) = default;
};

class NetworkTest : public ::testing::Test {
 protected:
  NetworkTest() { attachAll(net); }

  void attachAll(Network& n) {
    for (NodeId id = 0; id < kNumNodes; ++id) {
      n.attach(id, [this, id](NodeId from, const Message&) {
        arrivals.push_back({loop.now(), from, id});
      });
    }
  }

  EventLoop loop{1};
  Network net{loop, {.baseDelay = 5, .perHopDelay = 10, .dropProbability = 0}};
  std::vector<Arrival> arrivals;
};

TEST(RingDistance, IsTheShorterWayAround) {
  EXPECT_EQ(ringDistance(0, 0), 0);
  EXPECT_EQ(ringDistance(0, 1), 1);
  EXPECT_EQ(ringDistance(0, 2), 2);
  EXPECT_EQ(ringDistance(0, 3), 2);
  EXPECT_EQ(ringDistance(0, 4), 1);
  EXPECT_EQ(ringDistance(4, 1), 2);
  EXPECT_EQ(ringDistance(kFirstClientId, 3), 0);
}

TEST_F(NetworkTest, FiveHandlersReceiveAfterTheConfiguredDelays) {
  for (NodeId from = 0; from < kNumNodes; ++from) {
    for (NodeId to = 0; to < kNumNodes; ++to) {
      arrivals.clear();
      const Time start = loop.now();
      net.send(from, to, CatchUp{0});
      loop.runUntil(start + 100);
      const Time expected = from == to ? 0 : 5 + 10 * ringDistance(from, to);
      EXPECT_EQ(arrivals, (std::vector<Arrival>{{start + expected, from, to}}));
    }
  }
}

TEST_F(NetworkTest, DroppedMessagesNeverArrive) {
  Network lossy(loop, {.baseDelay = 5, .perHopDelay = 10, .dropProbability = 1});
  attachAll(lossy);
  for (int i = 0; i < 20; ++i) lossy.send(0, 1, CatchUp{0});
  loop.runUntil(1000);
  EXPECT_TRUE(arrivals.empty());
  EXPECT_EQ(lossy.sent<CatchUp>(), 20u);
}

TEST_F(NetworkTest, DropRateIsRoughlyHonoured) {
  Network lossy(loop, {.baseDelay = 5, .perHopDelay = 10, .dropProbability = 0.3});
  attachAll(lossy);
  for (int i = 0; i < 2000; ++i) lossy.send(0, 1, CatchUp{0});
  loop.runUntil(1000);
  EXPECT_NEAR(static_cast<double>(arrivals.size()), 1400, 100);
}

TEST_F(NetworkTest, DownLinksLoseMessagesBothWaysUntilRestored) {
  net.setLinkUp(0, 1, false);
  net.send(0, 1, CatchUp{0});
  net.send(1, 0, CatchUp{0});
  net.send(0, 2, CatchUp{0});
  loop.runUntil(100);
  EXPECT_EQ(arrivals, (std::vector<Arrival>{{25, 0, 2}}));

  net.setLinkUp(1, 0, true);
  net.send(0, 1, CatchUp{0});
  loop.runUntil(200);
  EXPECT_EQ(arrivals.size(), 2u);
}

TEST_F(NetworkTest, LinkFailureLosesMessagesInFlight) {
  net.send(0, 1, CatchUp{0});
  loop.at(10, [&] { net.setLinkUp(0, 1, false); });
  loop.runUntil(100);
  EXPECT_TRUE(arrivals.empty());
}

TEST_F(NetworkTest, CrashedNodesNeitherReceiveNorSend) {
  net.crash(1);
  net.send(0, 1, CatchUp{0});
  net.send(1, 0, CatchUp{0});
  net.send(1, 1, CatchUp{0});
  loop.runUntil(100);
  EXPECT_TRUE(arrivals.empty());

  net.restart(1);
  net.send(0, 1, CatchUp{0});
  loop.runUntil(200);
  EXPECT_EQ(arrivals.size(), 1u);
}

TEST_F(NetworkTest, CountsRemoteMessagesByType) {
  net.send(0, 1, Prepare{});
  net.send(0, 2, Prepare{});
  net.send(0, 0, Prepare{});
  net.send(0, 1, Accept{});
  EXPECT_EQ(net.sent<Prepare>(), 2u);
  EXPECT_EQ(net.sent<Accept>(), 1u);
  EXPECT_EQ(net.sent<Decided>(), 0u);
}

}  // namespace
}  // namespace orbitkv
