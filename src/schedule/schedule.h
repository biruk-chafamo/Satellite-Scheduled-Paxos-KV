#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/types.h"

namespace orbitkv {

// All intervals are half open: [start, end).
struct Window {
  NodeId owner = 0;
  Time start = 0;
  Time end = 0;
  friend bool operator==(const Window&, const Window&) = default;
};

struct Outage {
  NodeId a = 0;
  NodeId b = 0;
  Time start = 0;
  Time end = 0;
  friend bool operator==(const Outage&, const Outage&) = default;
};

class ScheduleError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The ownership timeline every replica and client is given in advance. Windows are contiguous
// from time 0 and are identified by their position.
class Schedule {
 public:
  // Throws ScheduleError on overlaps, gaps, empty intervals or unknown nodes.
  explicit Schedule(std::vector<Window> windows, std::vector<Outage> outages = {});

  // Text format: see schedules/ring5.sched. Errors name the offending line.
  static Schedule parse(const std::string& text);
  static Schedule load(const std::string& path);

  // Ownership rotating 0, 1, 2, 3, 4, 0, ... in equal windows.
  static Schedule ring(int numWindows, Time windowLength);

  NodeId owner(WindowId window) const { return windows_.at(window).owner; }
  // Empty before time 0 and after the last window.
  std::optional<WindowId> windowAt(Time time) const;

  const std::vector<Window>& windows() const { return windows_; }
  const std::vector<Outage>& outages() const { return outages_; }
  WindowId numWindows() const { return static_cast<WindowId>(windows_.size()); }
  Time end() const { return windows_.back().end; }

 private:
  std::vector<Window> windows_;
  std::vector<Outage> outages_;
};

// Checks one window against the end of the previous one (0 for the first), or one outage.
// Throws ScheduleError without position information.
void validateWindow(const Window& window, Time previousEnd);
void validateOutage(const Outage& outage);

}  // namespace orbitkv
