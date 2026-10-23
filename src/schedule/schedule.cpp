#include "schedule/schedule.h"

#include <algorithm>
#include <utility>

namespace orbitkv {
namespace {

void validateNode(NodeId id, const char* role) {
  if (!isReplica(id)) {
    throw ScheduleError(std::string(role) + " " + std::to_string(id) + " is outside 0 to " +
                        std::to_string(kNumNodes - 1));
  }
}

void validateInterval(Time start, Time end) {
  if (end <= start) {
    throw ScheduleError("interval [" + std::to_string(start) + ", " + std::to_string(end) +
                        ") is empty");
  }
}

}  // namespace

void validateWindow(const Window& window, Time previousEnd) {
  validateNode(window.owner, "owner");
  validateInterval(window.start, window.end);
  const std::string where = "window starts at " + std::to_string(window.start) +
                            " but the previous one ends at " + std::to_string(previousEnd);
  if (window.start < previousEnd) throw ScheduleError("overlap: " + where);
  if (window.start > previousEnd) throw ScheduleError("gap: " + where);
}

void validateOutage(const Outage& outage) {
  validateNode(outage.a, "node");
  validateNode(outage.b, "node");
  if (outage.a == outage.b) throw ScheduleError("outage needs two different nodes");
  validateInterval(outage.start, outage.end);
}

Schedule::Schedule(std::vector<Window> windows, std::vector<Outage> outages)
    : windows_(std::move(windows)), outages_(std::move(outages)) {
  if (windows_.empty()) throw ScheduleError("schedule has no windows");
  Time previousEnd = 0;
  for (const Window& window : windows_) {
    validateWindow(window, previousEnd);
    previousEnd = window.end;
  }
  for (const Outage& outage : outages_) validateOutage(outage);
}

Schedule Schedule::ring(int numWindows, Time windowLength) {
  std::vector<Window> windows;
  for (int w = 0; w < numWindows; ++w) {
    windows.push_back({w % kNumNodes, w * windowLength, (w + 1) * windowLength});
  }
  return Schedule(std::move(windows));
}

std::optional<WindowId> Schedule::windowAt(Time time) const {
  if (time < 0 || time >= end()) return std::nullopt;
  const auto next = std::upper_bound(windows_.begin(), windows_.end(), time,
                                     [](Time t, const Window& w) { return t < w.start; });
  return next - windows_.begin() - 1;
}

}  // namespace orbitkv
