#include "paxos/quorum.h"

#include <algorithm>
#include <tuple>

#include "sim/network.h"

namespace orbitkv {
namespace {

// The smallest set containing the owner that meets every given pair. Several sets can tie; the
// one closest to the owner wins, and then the one reaching furthest around the ring, which
// leaves out the owner's successor. Any choice is safe as long as all nodes make the same one.
NodeSet smallestPrepareQuorum(NodeId owner, const std::vector<NodeSet>& pairs) {
  NodeSet best = NodeSet::all();
  auto bestRank = std::tuple(kNumNodes + 1, 0, 0);
  for (std::uint32_t bits = 0; bits < kNumNodeSets; ++bits) {
    const NodeSet candidate = NodeSet::fromBits(bits);
    const bool valid =
        candidate.contains(owner) &&
        std::all_of(pairs.begin(), pairs.end(), [&](NodeSet p) { return candidate.intersects(p); });
    if (!valid) continue;
    int distance = 0;
    int reach = 0;
    for (int offset = 1; offset < kNumNodes; ++offset) {
      const NodeId member = (owner + offset) % kNumNodes;
      if (!candidate.contains(member)) continue;
      distance += ringDistance(owner, member);
      reach += offset;
    }
    const auto rank = std::tuple(candidate.size(), distance, -reach);
    if (rank < bestRank) {
      best = candidate;
      bestRank = rank;
    }
  }
  return best;
}

}  // namespace

std::ostream& operator<<(std::ostream& os, NodeSet set) {
  os << '{';
  const char* separator = "";
  for (NodeId id = 0; id < kNumNodes; ++id) {
    if (!set.contains(id)) continue;
    os << separator << id;
    separator = ",";
  }
  return os << '}';
}

QuorumPolicy::QuorumPolicy(const Schedule& schedule) {
  for (const Window& window : schedule.windows()) owners_.push_back(window.owner);
}

bool MajorityPolicy::isPrepareQuorum(Ballot, NodeSet promised) const {
  return promised.size() > kNumNodes / 2;
}

bool MajorityPolicy::isAcceptQuorum(Ballot, NodeSet accepted) const {
  return accepted.size() > kNumNodes / 2;
}

bool UnsafeFallbackPolicy::isPrepareQuorumAfterTimeout(Ballot ballot, NodeSet promised) const {
  return isPrepareQuorum(ballot, promised) || promised.size() > kNumNodes / 2;
}

ScheduledPolicy::ScheduledPolicy(const Schedule& schedule) : QuorumPolicy(schedule) {
  std::vector<NodeSet> earlierPairs;
  for (const Window& window : schedule.windows()) {
    const NodeSet pair{window.owner, (window.owner + 1) % kNumNodes};
    prepareQuorums_.push_back(smallestPrepareQuorum(window.owner, earlierPairs));
    acceptQuorums_.push_back(pair);
    if (std::find(earlierPairs.begin(), earlierPairs.end(), pair) == earlierPairs.end()) {
      earlierPairs.push_back(pair);
    }
  }
}

}  // namespace orbitkv
