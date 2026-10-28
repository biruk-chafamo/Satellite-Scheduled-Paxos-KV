#include "sim/faults.h"

#include <algorithm>
#include <utility>

#include "sim/random.h"

namespace orbitkv {

FaultPlan randomFaultPlan(const Schedule& schedule, const RandomFaults& faults,
                          std::mt19937_64& rng) {
  FaultPlan plan;
  for (Time& skew : plan.skew) {
    if (chance(rng, faults.rate)) skew = uniformInt(rng, -faults.maxSkew, faults.maxSkew);
  }
  for (WindowId w = 0; w < schedule.numWindows(); ++w) {
    if (chance(rng, faults.rate)) plan.lateStart[w] = uniformInt(rng, 1, faults.maxLateStart);
    if (!chance(rng, faults.rate)) continue;

    const Window& window = schedule.windows()[w];
    const Time start = uniformInt(rng, window.start, window.end - 1);
    const Time end = start + uniformInt(rng, 1, std::max<Time>(1, faults.maxOutage));
    const auto a = static_cast<NodeId>(uniformInt(rng, 0, kNumNodes - 1));
    const NodeId next = (a + 1) % kNumNodes;
    switch (uniformInt(rng, 0, 2)) {
      case 0: {
        const auto hops = static_cast<NodeId>(uniformInt(rng, 1, kNumNodes - 1));
        plan.extraOutages.push_back({a, (a + hops) % kNumNodes, start, end});
        break;
      }
      case 1:
        for (NodeId b = 0; b < kNumNodes; ++b) {
          if (b != a) plan.extraOutages.push_back({a, b, start, end});
        }
        break;
      default:
        for (NodeId b = 0; b < kNumNodes; ++b) {
          if (b == a || b == next) continue;
          plan.extraOutages.push_back({a, b, start, end});
          plan.extraOutages.push_back({next, b, start, end});
        }
    }
  }
  return plan;
}

Faults::Faults(EventLoop& loop, Network& network, const Schedule& schedule, FaultPlan plan)
    : loop_(loop), network_(network), schedule_(schedule), plan_(std::move(plan)) {
  for (const Outage& outage : schedule_.outages()) apply(outage);
  for (const Outage& outage : plan_.extraOutages) apply(outage);
}

void Faults::apply(const Outage& outage) {
  const auto [a, b] = std::minmax(outage.a, outage.b);
  loop_.at(outage.start, [this, a = a, b = b] {
    if (activeOutages_[a][b]++ == 0) network_.setLinkUp(a, b, false);
  });
  loop_.at(outage.end, [this, a = a, b = b] {
    if (--activeOutages_[a][b] == 0) network_.setLinkUp(a, b, true);
  });
}

std::optional<WindowId> Faults::windowSeenBy(NodeId node) const {
  const Time local = loop_.now() + plan_.skew.at(node);
  const std::optional<WindowId> window = schedule_.windowAt(local);
  if (!window || schedule_.owner(*window) != node) return window;
  const auto late = plan_.lateStart.find(*window);
  if (late == plan_.lateStart.end()) return window;
  if (local >= schedule_.windows()[*window].start + late->second) return window;
  // The late owner still thinks the previous window is running.
  return *window == 0 ? std::nullopt : std::optional<WindowId>(*window - 1);
}

bool Faults::believesItIsOwner(NodeId node) const {
  const std::optional<WindowId> window = windowSeenBy(node);
  return window && schedule_.owner(*window) == node;
}

}  // namespace orbitkv
