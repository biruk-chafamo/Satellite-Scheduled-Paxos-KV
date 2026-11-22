#include "check/linearizability.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

namespace orbitkv {
namespace {

// Builders for hand-written histories: times first, then what happened.
Operation put(Time from, std::optional<Time> to, std::string v, std::string key = "k") {
  return {{0, 0, OpKind::kPut, std::move(key), std::move(v)}, "", from, to};
}
Operation append(Time from, std::optional<Time> to, std::string v) {
  return {{0, 0, OpKind::kAppend, "k", std::move(v)}, "", from, to};
}
Operation get(Time from, std::optional<Time> to, std::string result, std::string key = "k") {
  return {{0, 0, OpKind::kGet, std::move(key), ""}, std::move(result), from, to};
}

struct Case {
  const char* name;
  bool linearizable;
  std::vector<Operation> history;
};

class Linearizability : public ::testing::TestWithParam<Case> {};

TEST_P(Linearizability, MatchesTheHandWrittenVerdict) {
  const auto result = checkLinearizability(GetParam().history);
  EXPECT_EQ(result.ok, GetParam().linearizable) << result;
}

INSTANTIATE_TEST_SUITE_P(
    HandWritten, Linearizability,
    ::testing::Values(
        Case{"Empty", true, {}},
        Case{"Sequential", true, {put(0, 1, "a"), append(2, 3, "b"), get(4, 5, "ab")}},
        Case{"MissingKeyReadsEmpty", true, {get(0, 1, "")}},
        Case{"ConcurrentReadSeesOldValue", true, {put(0, 1, "a"), put(2, 9, "b"), get(3, 4, "a")}},
        Case{"ConcurrentReadSeesNewValue", true, {put(0, 1, "a"), put(2, 9, "b"), get(3, 4, "b")}},
        Case{"ConcurrentAppendsInEitherOrder",
             true,
             {append(0, 5, "a"), append(0, 5, "b"), get(6, 7, "ba")}},
        Case{"OverlapDecidedByLaterRead",
             true,
             {put(0, 10, "a"), put(1, 9, "b"), get(2, 3, "b"), get(11, 12, "a")}},
        Case{"LostWriteThatTookEffect", true, {put(0, std::nullopt, "a"), get(100, 101, "a")}},
        Case{"LostWriteThatDidNot", true, {put(0, std::nullopt, "a"), get(100, 101, "")}},
        Case{"KeysAreIndependent",
             true,
             {put(0, 1, "a", "x"), put(0, 1, "b", "y"), get(2, 3, "a", "x"), get(2, 3, "b", "y")}},

        Case{"StaleRead", false, {put(0, 1, "a"), put(2, 3, "b"), get(4, 5, "a")}},
        Case{"ReadFromNowhere", false, {put(0, 1, "a"), get(2, 3, "z")}},
        Case{"ReadBeforeTheWrite", false, {get(0, 1, "a"), put(2, 3, "a")}},
        Case{"ReadsGoBackwards",
             false,
             {put(0, 1, "a"), put(2, 20, "b"), get(3, 4, "b"), get(5, 6, "a")}},
        Case{"DuplicatedAppend", false, {append(0, 1, "a"), get(2, 3, "aa")}},
        Case{"LostAppend", false, {append(0, 1, "a"), append(2, 3, "b"), get(4, 5, "b")}},
        Case{"LostWriteSeenThenGone",
             false,
             {put(0, std::nullopt, "a"), get(1, 2, "a"), get(3, 4, "")}},
        Case{"OneBadKeyIsEnough",
             false,
             {put(0, 1, "a", "x"), get(2, 3, "a", "x"), get(2, 3, "?", "y")}}),
    [](const auto& info) { return info.param.name; });

TEST(LinearizabilityResult, NamesTheKeyAndPrintsItsOperations) {
  const auto result = checkLinearizability({put(0, 1, "a"), put(2, 3, "b"), get(4, 5, "a")});
  EXPECT_EQ(result.key, "k");
  std::ostringstream os;
  os << result;
  EXPECT_NE(os.str().find("[4, 5] Get[0#0](k) -> \"a\""), std::string::npos) << os.str();
}

TEST(History, PairsReturnsWithInvocations) {
  History history;
  const Op first{100, 1, OpKind::kGet, "k", ""}, second{101, 1, OpKind::kGet, "k", ""};
  history.invoke(first, 5);
  history.invoke(second, 6);
  history.complete(first, "v", 9);
  ASSERT_EQ(history.operations().size(), 2u);
  EXPECT_EQ(history.operations()[0].returned, 9);
  EXPECT_EQ(history.operations()[0].output, "v");
  EXPECT_EQ(history.operations()[1].returned, std::nullopt);
}

}  // namespace
}  // namespace orbitkv
