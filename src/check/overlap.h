#pragma once

#include <optional>
#include <ostream>
#include <stdexcept>

#include "core/types.h"
#include "paxos/quorum.h"

namespace orbitkv {

// Two sets that break agreement: `accept` could decide an op at the earlier ballot while
// `prepare` completes phase 1 of the later ballot without hearing about it.
struct OverlapViolation {
  Ballot later;
  NodeSet prepare;
  Ballot earlier;
  NodeSet accept;
};

std::ostream& operator<<(std::ostream& os, const OverlapViolation& violation);

// For every ballot in the policy's schedule, up to attemptsPerWindow attempts in each window,
// checks that every set that completes prepare meets every set that completes accept at every
// earlier ballot. Enumerates all 32 subsets. Returns the first violation, or nothing if the
// policy is safe within that bound.
std::optional<OverlapViolation> findOverlapViolation(const QuorumPolicy& policy,
                                                     int attemptsPerWindow = 3);

class UnsafePolicyError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Throws UnsafePolicyError, naming the violation, if there is one.
void requireOverlap(const QuorumPolicy& policy);

}  // namespace orbitkv
