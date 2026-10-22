#include "sim/event_loop.h"

#include <gtest/gtest.h>

#include <functional>
#include <utility>
#include <vector>

#include "sim/random.h"

namespace orbitkv {
namespace {

using Trace = std::vector<std::pair<Time, int>>;

TEST(EventLoop, RunsEventsInTimeOrder) {
  EventLoop loop;
  Trace trace;
  for (int t : {30, 10, 20}) loop.at(t, [&, t] { trace.emplace_back(loop.now(), t); });
  loop.runUntil(100);
  EXPECT_EQ(trace, (Trace{{10, 10}, {20, 20}, {30, 30}}));
  EXPECT_EQ(loop.now(), 100);
}

TEST(EventLoop, TiesRunInInsertionOrder) {
  EventLoop loop;
  std::vector<int> order;
  for (int i = 0; i < 50; ++i) loop.at(5, [&, i] { order.push_back(i); });
  loop.runUntil(5);
  ASSERT_EQ(order.size(), 50u);
  for (int i = 0; i < 50; ++i) EXPECT_EQ(order[i], i);
}

TEST(EventLoop, RunUntilIsInclusiveAndLeavesLaterEvents) {
  EventLoop loop;
  int ran = 0;
  loop.at(10, [&] { ++ran; });
  loop.at(11, [&] { ++ran; });
  loop.runUntil(10);
  EXPECT_EQ(ran, 1);
  EXPECT_EQ(loop.pending(), 1u);
}

TEST(EventLoop, CallbacksCanScheduleMoreWork) {
  EventLoop loop;
  std::vector<Time> ticks;
  std::function<void()> tick = [&] {
    ticks.push_back(loop.now());
    if (ticks.size() < 4) loop.after(5, tick);
  };
  loop.after(5, tick);
  loop.runUntil(100);
  EXPECT_EQ(ticks, (std::vector<Time>{5, 10, 15, 20}));
}

TEST(EventLoop, PastTimesRunNow) {
  EventLoop loop;
  Time ranAt = -1;
  loop.at(20, [&] { loop.at(3, [&] { ranAt = loop.now(); }); });
  loop.runUntil(50);
  EXPECT_EQ(ranAt, 20);
}

Trace randomTrace(std::uint64_t seed) {
  EventLoop loop(seed);
  Trace trace;
  std::function<void(int)> spawn = [&](int id) {
    trace.emplace_back(loop.now(), id);
    if (trace.size() > 200) return;
    const auto children = uniformInt(loop.rng(), 1, 2);
    for (int c = 0; c < children; ++c) {
      loop.after(uniformInt(loop.rng(), 0, 9), [&, id, c] { spawn(id * 2 + c); });
    }
  };
  loop.at(0, [&] { spawn(1); });
  loop.runUntil(1000);
  return trace;
}

TEST(EventLoop, SameSeedGivesTheSameTrace) {
  EXPECT_EQ(randomTrace(7), randomTrace(7));
  EXPECT_NE(randomTrace(7), randomTrace(8));
}

TEST(EventLoop, RandomHelpersStayInRange) {
  EventLoop loop(1);
  int hits = 0;
  for (int i = 0; i < 10000; ++i) {
    const auto x = uniformInt(loop.rng(), -2, 3);
    ASSERT_GE(x, -2);
    ASSERT_LE(x, 3);
    hits += chance(loop.rng(), 0.25);
  }
  EXPECT_NEAR(hits, 2500, 200);
  EXPECT_FALSE(chance(loop.rng(), 0));
  EXPECT_TRUE(chance(loop.rng(), 1));
}

}  // namespace
}  // namespace orbitkv
