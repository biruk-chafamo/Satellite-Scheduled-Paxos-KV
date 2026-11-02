#include "paxos/acceptor.h"

#include <gtest/gtest.h>

#include <vector>

namespace orbitkv {
namespace {

const Op kX{100, 1, OpKind::kPut, "k", "x"};
const Op kY{101, 1, OpKind::kPut, "k", "y"};
const Ballot kLow{1, 0}, kMid{1, 1}, kHigh{2, 0};

struct Step {
  Message request;
  Message reply;
};

struct Transition {
  const char* name;
  std::vector<Step> steps;
};

class AcceptorTransitions : public ::testing::TestWithParam<Transition> {};

TEST_P(AcceptorTransitions, RepliesAsPaxosRequires) {
  AcceptorState state;
  Acceptor acceptor(state);
  for (const Step& step : GetParam().steps) {
    const Message reply = std::holds_alternative<Prepare>(step.request)
                              ? acceptor.onPrepare(std::get<Prepare>(step.request))
                              : acceptor.onAccept(std::get<Accept>(step.request));
    EXPECT_EQ(reply, step.reply) << "for " << step.request << " got " << reply;
  }
}

INSTANTIATE_TEST_SUITE_P(
    Table, AcceptorTransitions,
    ::testing::Values(
        Transition{"FirstPrepare", {{Prepare{0, kLow}, Promise{0, kLow, {}}}}},
        Transition{
            "HigherPrepare",
            {{Prepare{0, kLow}, Promise{0, kLow, {}}}, {Prepare{0, kMid}, Promise{0, kMid, {}}}}},
        Transition{
            "EqualPrepare",
            {{Prepare{0, kMid}, Promise{0, kMid, {}}}, {Prepare{0, kMid}, Reject{0, kMid, kMid}}}},
        Transition{"LowerPrepare",
                   {{Prepare{0, kHigh}, Promise{0, kHigh, {}}},
                    {Prepare{0, kMid}, Reject{0, kMid, kHigh}}}},
        Transition{"AcceptWithoutPrepare", {{Accept{0, kLow, kX}, Accepted{0, kLow}}}},
        Transition{
            "AcceptAtPromise",
            {{Prepare{0, kMid}, Promise{0, kMid, {}}}, {Accept{0, kMid, kX}, Accepted{0, kMid}}}},
        Transition{
            "AcceptAbovePromise",
            {{Prepare{0, kLow}, Promise{0, kLow, {}}}, {Accept{0, kHigh, kX}, Accepted{0, kHigh}}}},
        Transition{"AcceptBelowPromise",
                   {{Prepare{0, kHigh}, Promise{0, kHigh, {}}},
                    {Accept{0, kLow, kX}, Reject{0, kLow, kHigh}},
                    {Prepare{0, {3, 0}}, Promise{0, {3, 0}, {}}}}},
        Transition{"AcceptRaisesThePromise",
                   {{Accept{0, kHigh, kX}, Accepted{0, kHigh}},
                    {Prepare{0, kMid}, Reject{0, kMid, kHigh}},
                    {Accept{0, kMid, kY}, Reject{0, kMid, kHigh}}}},
        Transition{"PromiseReportsAccepted",
                   {{Accept{0, kLow, kX}, Accepted{0, kLow}},
                    {Prepare{0, kHigh}, Promise{0, kHigh, AcceptedValue{kLow, kX}}}}},
        Transition{"PromiseReportsLatestAccepted",
                   {{Accept{0, kLow, kX}, Accepted{0, kLow}},
                    {Accept{0, kMid, kY}, Accepted{0, kMid}},
                    {Prepare{0, kHigh}, Promise{0, kHigh, AcceptedValue{kMid, kY}}}}},
        Transition{"SlotsAreIndependent",
                   {{Accept{0, kHigh, kX}, Accepted{0, kHigh}},
                    {Prepare{1, kLow}, Promise{1, kLow, {}}}}}),
    [](const auto& info) { return info.param.name; });

TEST(Acceptor, StateSurvivesRestart) {
  AcceptorState disk;
  {
    Acceptor beforeCrash(disk);
    beforeCrash.onAccept({0, kLow, kX});
    beforeCrash.onPrepare({0, kHigh});
  }
  Acceptor afterRestart(disk);
  EXPECT_EQ(afterRestart.onAccept({0, kMid, kY}), Message(Reject{0, kMid, kHigh}));
  EXPECT_EQ(afterRestart.onPrepare({0, {3, 0}}),
            Message(Promise{0, {3, 0}, AcceptedValue{kLow, kX}}));
}

}  // namespace
}  // namespace orbitkv
