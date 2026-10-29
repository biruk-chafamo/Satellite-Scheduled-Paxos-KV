#include "paxos/quorum.h"

namespace orbitkv {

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

bool MajorityPolicy::isPrepareQuorum(Ballot, NodeSet promised) const {
  return promised.size() > kNumNodes / 2;
}

bool MajorityPolicy::isAcceptQuorum(Ballot, NodeSet accepted) const {
  return accepted.size() > kNumNodes / 2;
}

}  // namespace orbitkv
