#pragma once

#include <array>
#include <map>
#include <optional>
#include <random>
#include <vector>

#include "core/types.h"
#include "schedule/schedule.h"
#include "sim/event_loop.h"
#include "sim/network.h"

namespace orbitkv {

// Ways the real world departs from the published schedule.
struct FaultPlan {
  // Node i reads its clock as now + skew[i].
  std::array<Time, kNumNodes> skew{};
  // Window -> how long after its start the owner notices that it owns it.
  std::map<WindowId, Time> lateStart;
  // Outages nobody planned for.
  std::vector<Outage> extraOutages;
};

struct RandomFaults {
  double rate = 0;  // Chance of a skew per node, and of a late owner and an outage per window.
  Time maxSkew = 0;
  Time maxLateStart = 0;
  Time maxOutage = 0;
};

// Each random outage cuts one link, one satellite, or two neighbouring satellites off from the
// rest, with equal probability. The last case leaves the pair able to talk to each other.
FaultPlan randomFaultPlan(const Schedule& schedule, const RandomFaults& faults,
                          std::mt19937_64& rng);

// Drives the network's links from the schedule's outages plus the plan's, and answers which
// window each node believes it is in.
class Faults {
 public:
  Faults(EventLoop& loop, Network& network, const Schedule& schedule, FaultPlan plan = {});
  Faults(const Faults&) = delete;
  Faults& operator=(const Faults&) = delete;

  std::optional<WindowId> windowSeenBy(NodeId node) const;
  bool believesItIsOwner(NodeId node) const;

 private:
  void apply(const Outage& outage);

  EventLoop& loop_;
  Network& network_;
  const Schedule& schedule_;
  FaultPlan plan_;
  // Overlapping outages of one link: the link is up only when the count is zero.
  std::array<std::array<int, kNumNodes>, kNumNodes> activeOutages_{};
};

}  // namespace orbitkv
