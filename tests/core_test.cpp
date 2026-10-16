#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "core/messages.h"
#include "core/types.h"

namespace orbitkv {
namespace {

const Op kPutOp{100, 1, OpKind::kPut, "k", "v"};

std::vector<Message> oneOfEach() {
  const Ballot b{2, 1};
  return {Prepare{3, b},         Promise{3, b, AcceptedValue{{1, 0}, kPutOp}},
          Reject{3, b, {4, 0}},  Accept{3, b, kPutOp},
          Accepted{3, b},        Decided{3, kPutOp},
          ClientRequest{kPutOp}, ClientReply{100, 1, "v"},
          Redirect{100, 1, 4},   CatchUp{3}};
}

TEST(Ballot, OrdersByWindowThenAttempt) {
  EXPECT_LT((Ballot{1, 9}), (Ballot{2, 0}));
  EXPECT_LT((Ballot{2, 0}), (Ballot{2, 1}));
  EXPECT_GT((Ballot{2, 3}), (Ballot{2, 1}));
  EXPECT_EQ((Ballot{2, 1}), (Ballot{2, 1}));
  EXPECT_NE((Ballot{2, 1}), (Ballot{2, 2}));
}

TEST(Ballot, NullIsSmallest) {
  EXPECT_TRUE(Ballot{}.isNull());
  EXPECT_FALSE((Ballot{0, 0}).isNull());
  EXPECT_LT(Ballot{}, (Ballot{0, 0}));
}

TEST(Message, VisitingReachesTheHeldType) {
  const auto isAccept = [](const Message& m) {
    return std::visit(
        Overloaded{[](const Accept&) { return true; }, [](const auto&) { return false; }}, m);
  };
  int accepts = 0;
  for (const Message& m : oneOfEach()) accepts += isAccept(m);
  EXPECT_EQ(accepts, 1);
}

TEST(Message, EveryTypeCanBeBuiltComparedAndPrinted) {
  const std::vector<Message> messages = oneOfEach();
  ASSERT_EQ(messages.size(), kNumMessageTypes);
  std::set<std::string> printed;
  for (std::size_t i = 0; i < messages.size(); ++i) {
    EXPECT_EQ(messages[i].index(), i);
    printed.insert(toString(messages[i]));
    for (std::size_t j = 0; j < messages.size(); ++j) {
      EXPECT_EQ(messages[i] == messages[j], i == j);
    }
  }
  EXPECT_EQ(printed.size(), kNumMessageTypes);
}

TEST(Message, PrintedFormIsReadable) {
  EXPECT_EQ(toString(Prepare{3, {2, 1}}), "Prepare{slot=3 ballot=(2,1)}");
  EXPECT_EQ(toString(Promise{3, {2, 1}, std::nullopt}),
            "Promise{slot=3 ballot=(2,1) accepted=none}");
  EXPECT_EQ(toString(Accept{3, {2, 1}, kPutOp}), "Accept{slot=3 ballot=(2,1) op=Put[100#1](k, v)}");
}

}  // namespace
}  // namespace orbitkv
