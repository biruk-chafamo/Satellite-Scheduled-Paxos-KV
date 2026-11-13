#include "kv/state_machine.h"

#include <gtest/gtest.h>

#include <vector>

namespace orbitkv {
namespace {

Op get(NodeId client, std::int64_t seq, std::string key) {
  return {client, seq, OpKind::kGet, std::move(key), ""};
}

TEST(StateMachine, AppliesInOrder) {
  StateMachine sm;
  EXPECT_EQ(sm.apply({1, 1, OpKind::kPut, "k", "a"}), "");
  EXPECT_EQ(sm.apply({1, 2, OpKind::kAppend, "k", "b"}), "");
  EXPECT_EQ(sm.apply(get(2, 1, "k")), "ab");
  sm.apply({1, 3, OpKind::kPut, "k", "c"});
  EXPECT_EQ(sm.apply(get(2, 2, "k")), "c");
}

TEST(StateMachine, MissingKeysReadEmptyAndAppendCreates) {
  StateMachine sm;
  EXPECT_EQ(sm.apply(get(1, 1, "k")), "");
  sm.apply({1, 2, OpKind::kAppend, "k", "x"});
  EXPECT_EQ(sm.apply(get(1, 3, "k")), "x");
}

TEST(StateMachine, DuplicateAppendIsAppliedOnce) {
  StateMachine sm;
  const Op append{1, 1, OpKind::kAppend, "k", "x"};
  sm.apply(append);
  sm.apply(append);
  EXPECT_EQ(sm.apply(get(2, 1, "k")), "x");
}

TEST(StateMachine, RepeatedGetReturnsTheSavedReply) {
  StateMachine sm;
  sm.apply({1, 1, OpKind::kPut, "k", "old"});
  EXPECT_EQ(sm.apply(get(2, 1, "k")), "old");
  sm.apply({1, 2, OpKind::kPut, "k", "new"});
  EXPECT_EQ(sm.apply(get(2, 1, "k")), "old");
  EXPECT_EQ(sm.apply(get(2, 2, "k")), "new");
}

TEST(StateMachine, StaleRepeatDoesNotOverwriteLaterWrites) {
  StateMachine sm;
  const Op first{1, 1, OpKind::kPut, "k", "first"};
  sm.apply(first);
  sm.apply({1, 2, OpKind::kPut, "k", "second"});
  sm.apply(first);
  EXPECT_EQ(sm.apply(get(2, 1, "k")), "second");
  EXPECT_TRUE(sm.isApplied(1, 1));
  EXPECT_EQ(sm.savedReply(1, 1), std::nullopt);
}

TEST(StateMachine, StateDependsOnlyOnTheLog) {
  const std::vector<Op> log{{1, 1, OpKind::kPut, "a", "1"},
                            {2, 1, OpKind::kAppend, "a", "2"},
                            {1, 1, OpKind::kPut, "a", "1"},
                            get(3, 1, "a")};
  StateMachine x, y;
  for (const Op& op : log) x.apply(op);
  for (const Op& op : log) y.apply(op);
  EXPECT_EQ(x, y);
}

}  // namespace
}  // namespace orbitkv
