#include "sim/faults.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>

namespace orbitkv {
namespace {

class FaultsTest : public ::testing::Test {
 protected:
  EventLoop loop{1};
  Network net{loop, {}};
};

TEST_F(FaultsTest, ScheduledOutageTakesTheLinkDownAndBackUpOnTime) {
  const Schedule schedule = Schedule::parse("window 0 0 1000\noutage 3 1 100 200\n");
  Faults faults(loop, net, schedule);
  loop.runUntil(99);
  EXPECT_TRUE(net.isLinkUp(1, 3));
  loop.runUntil(100);
  EXPECT_FALSE(net.isLinkUp(1, 3));
  EXPECT_FALSE(net.isLinkUp(3, 1));
  EXPECT_TRUE(net.isLinkUp(1, 2));
  loop.runUntil(199);
  EXPECT_FALSE(net.isLinkUp(1, 3));
  loop.runUntil(200);
  EXPECT_TRUE(net.isLinkUp(1, 3));
}

TEST_F(FaultsTest, OverlappingOutagesKeepTheLinkDownUntilTheLastEnds) {
  const Schedule schedule = Schedule::parse("window 0 0 1000\noutage 0 1 100 300\n");
  Faults faults(loop, net, schedule,
                {.skew = {}, .lateStart = {}, .extraOutages = {{1, 0, 200, 400}}});
  loop.runUntil(300);
  EXPECT_FALSE(net.isLinkUp(0, 1));
  loop.runUntil(400);
  EXPECT_TRUE(net.isLinkUp(0, 1));
}

TEST_F(FaultsTest, SkewedNodeSeesTheWindowChangeAtTheShiftedTime) {
  const Schedule schedule = Schedule::ring(3, 100);
  FaultPlan plan;
  plan.skew[1] = 20;
  plan.skew[2] = -20;
  Faults faults(loop, net, schedule, plan);
  EXPECT_EQ(faults.windowSeenBy(2), std::nullopt);
  loop.runUntil(79);
  EXPECT_EQ(faults.windowSeenBy(1), 0);
  loop.runUntil(80);
  EXPECT_EQ(faults.windowSeenBy(1), 1);
  EXPECT_EQ(faults.windowSeenBy(0), 0);
  loop.runUntil(119);
  EXPECT_EQ(faults.windowSeenBy(2), 0);
  loop.runUntil(120);
  EXPECT_EQ(faults.windowSeenBy(2), 1);
}

TEST_F(FaultsTest, OppositeSkewsMakeTwoNodesOwnTheSameMoment) {
  const Schedule schedule = Schedule::ring(3, 100);
  FaultPlan plan;
  plan.skew[0] = -30;
  plan.skew[1] = 30;
  Faults faults(loop, net, schedule, plan);
  loop.runUntil(100);
  EXPECT_TRUE(faults.believesItIsOwner(0));
  EXPECT_TRUE(faults.believesItIsOwner(1));
  loop.runUntil(130);
  EXPECT_FALSE(faults.believesItIsOwner(0));
  EXPECT_TRUE(faults.believesItIsOwner(1));
}

TEST_F(FaultsTest, LateOwnerNoticesItsWindowAfterTheDelay) {
  const Schedule schedule = Schedule::ring(3, 100);
  FaultPlan plan;
  plan.lateStart[1] = 40;
  Faults faults(loop, net, schedule, plan);
  loop.runUntil(139);
  EXPECT_FALSE(faults.believesItIsOwner(1));
  EXPECT_EQ(faults.windowSeenBy(1), 0);
  EXPECT_EQ(faults.windowSeenBy(0), 1);  // Everyone else moved on: nobody owns this moment.
  loop.runUntil(140);
  EXPECT_TRUE(faults.believesItIsOwner(1));
}

TEST(RandomFaultPlan, DependsOnlyOnTheSeedAndStaysInBounds) {
  const Schedule schedule = Schedule::ring(50, 100);
  const RandomFaults faults{.rate = 0.5, .maxSkew = 30, .maxLateStart = 40, .maxOutage = 60};
  std::mt19937_64 a(5), b(5), c(6);
  const FaultPlan first = randomFaultPlan(schedule, faults, a);
  const FaultPlan second = randomFaultPlan(schedule, faults, b);
  const FaultPlan other = randomFaultPlan(schedule, faults, c);
  EXPECT_EQ(first.skew, second.skew);
  EXPECT_EQ(first.lateStart, second.lateStart);
  EXPECT_EQ(first.extraOutages, second.extraOutages);
  EXPECT_NE(first.extraOutages, other.extraOutages);

  EXPECT_NEAR(static_cast<double>(first.lateStart.size()), 25, 15);
  for (Time skew : first.skew) EXPECT_LE(std::abs(skew), 30);
  for (const auto& [window, delay] : first.lateStart) EXPECT_LE(delay, 40);
  ASSERT_FALSE(first.extraOutages.empty());
  for (const Outage& o : first.extraOutages) {
    EXPECT_NO_THROW(validateOutage(o));
    EXPECT_LE(o.end - o.start, 60);
  }
}

TEST(RandomFaultPlan, ZeroRateMeansNoFaults) {
  std::mt19937_64 rng(1);
  const FaultPlan plan = randomFaultPlan(
      Schedule::ring(50, 100), {.rate = 0, .maxSkew = 9, .maxLateStart = 9, .maxOutage = 9}, rng);
  EXPECT_EQ(plan.skew, (std::array<Time, kNumNodes>{}));
  EXPECT_TRUE(plan.lateStart.empty());
  EXPECT_TRUE(plan.extraOutages.empty());
}

}  // namespace
}  // namespace orbitkv
