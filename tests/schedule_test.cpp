#include "schedule/schedule.h"

#include <gtest/gtest.h>

#include <string>

namespace orbitkv {
namespace {

std::string parseError(const std::string& text) {
  try {
    Schedule::parse(text);
  } catch (const ScheduleError& e) {
    return e.what();
  }
  return "";
}

TEST(Schedule, SampleRingLoads) {
  const Schedule s = Schedule::load(ORBITKV_SOURCE_DIR "/schedules/ring5.sched");
  ASSERT_EQ(s.numWindows(), 10);
  for (WindowId w = 0; w < s.numWindows(); ++w) EXPECT_EQ(s.owner(w), w % kNumNodes);
  ASSERT_EQ(s.outages().size(), 3u);
  EXPECT_EQ(s.outages()[0], (Outage{0, 2, 1200, 1500}));
  EXPECT_EQ(s.windows(), Schedule::ring(10, 1000).windows());
}

TEST(Schedule, LookupsAtWindowBoundaries) {
  const Schedule s = Schedule::parse("window 3 0 100\nwindow 1 100 250\n");
  EXPECT_EQ(s.windowAt(-1), std::nullopt);
  EXPECT_EQ(s.windowAt(0), 0);
  EXPECT_EQ(s.windowAt(99), 0);
  EXPECT_EQ(s.windowAt(100), 1);
  EXPECT_EQ(s.windowAt(249), 1);
  EXPECT_EQ(s.windowAt(250), std::nullopt);
  EXPECT_EQ(s.owner(0), 3);
  EXPECT_EQ(s.owner(1), 1);
  EXPECT_EQ(s.end(), 250);
}

TEST(Schedule, CommentsAndBlankLinesAreIgnored) {
  const Schedule s = Schedule::parse("# header\n\n  window 0 0 10  # first\n\t\noutage 0 1 2 3\n");
  EXPECT_EQ(s.numWindows(), 1);
  EXPECT_EQ(s.outages().size(), 1u);
}

struct BadSchedule {
  const char* name;
  const char* text;
  const char* error;  // Expected fragment of the message.
};

class MalformedSchedule : public ::testing::TestWithParam<BadSchedule> {};

TEST_P(MalformedSchedule, IsRejectedWithAClearError) {
  const std::string error = parseError(GetParam().text);
  EXPECT_NE(error.find(GetParam().error), std::string::npos) << "got: " << error;
}

INSTANTIATE_TEST_SUITE_P(
    Cases, MalformedSchedule,
    ::testing::Values(
        BadSchedule{"Overlap", "window 0 0 100\nwindow 1 90 200\n", "line 2: overlap"},
        BadSchedule{"Gap", "window 0 0 100\nwindow 1 110 200\n", "line 2: gap"},
        BadSchedule{"LateStart", "window 0 10 100\n", "line 1: gap"},
        BadSchedule{"OwnerTooBig", "window 5 0 100\n", "line 1: owner 5 is outside 0 to 4"},
        BadSchedule{"OwnerNegative", "window -1 0 100\n", "owner -1 is outside"},
        BadSchedule{"OwnerHuge", "window 4294967296 0 100\n", "is outside 0 to 4"},
        BadSchedule{"EmptyWindow", "window 0 0 0\n", "is empty"},
        BadSchedule{"BackwardsWindow", "window 0 0 -5\n", "is empty"},
        BadSchedule{"NoWindows", "# nothing here\n", "no windows"},
        BadSchedule{"NotANumber", "window 0 zero 100\n", "start is not a number: 'zero'"},
        BadSchedule{"TrailingJunkInNumber", "window 0 0 100ms\n", "end is not a number"},
        BadSchedule{"MissingField", "window 0 0\n", "line 1: missing end"},
        BadSchedule{"ExtraField", "window 0 0 100 7\n", "unexpected text '7'"},
        BadSchedule{"UnknownDirective", "windw 0 0 100\n", "unknown directive 'windw'"},
        BadSchedule{"OutageNode", "window 0 0 100\noutage 0 9 1 2\n", "line 2: node 9"},
        BadSchedule{"OutageSelf", "window 0 0 100\noutage 1 1 1 2\n", "two different nodes"},
        BadSchedule{"OutageEmpty", "window 0 0 100\noutage 0 1 5 5\n", "is empty"}),
    [](const auto& info) { return info.param.name; });

TEST(Schedule, MissingFileIsAnError) {
  EXPECT_THROW(Schedule::load("/nonexistent.sched"), ScheduleError);
}

}  // namespace
}  // namespace orbitkv
