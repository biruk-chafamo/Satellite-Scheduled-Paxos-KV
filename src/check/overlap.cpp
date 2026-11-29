#include "check/overlap.h"

#include <array>
#include <bit>
#include <cstdint>
#include <sstream>

namespace orbitkv {

std::ostream& operator<<(std::ostream& os, const OverlapViolation& v) {
  return os << "prepare quorum " << v.prepare << " of ballot " << v.later
            << " misses accept quorum " << v.accept << " of ballot " << v.earlier;
}

std::optional<OverlapViolation> findOverlapViolation(const QuorumPolicy& policy,
                                                     int attemptsPerWindow) {
  // There are 32 node sets, so a collection of node sets fits in 32 bits as well.
  static_assert(kNumNodeSets <= 32);
  std::array<std::uint32_t, kNumNodeSets> disjoint{};  // Per set, the sets that miss it.
  for (std::uint32_t p = 0; p < kNumNodeSets; ++p) {
    for (std::uint32_t a = 0; a < kNumNodeSets; ++a) {
      if ((p & a) == 0) disjoint[p] |= 1u << a;
    }
  }

  // Whether two sets overlap does not depend on the ballots, so it is enough to remember each
  // accept set with the first ballot that allowed it.
  std::uint32_t acceptSeen = 0;
  std::array<Ballot, kNumNodeSets> firstBallot{};
  for (WindowId window = 0; window < policy.numWindows(); ++window) {
    for (std::int32_t attempt = 0; attempt < attemptsPerWindow; ++attempt) {
      const Ballot ballot{window, attempt};
      for (std::uint32_t p = 0; p < kNumNodeSets; ++p) {
        const std::uint32_t missed = disjoint[p] & acceptSeen;
        const NodeSet prepare = NodeSet::fromBits(p);
        if (missed == 0 || !(policy.isPrepareQuorum(ballot, prepare) ||
                             policy.isPrepareQuorumAfterTimeout(ballot, prepare))) {
          continue;
        }
        const auto a = static_cast<std::uint32_t>(std::countr_zero(missed));
        return OverlapViolation{ballot, prepare, firstBallot[a], NodeSet::fromBits(a)};
      }
      for (std::uint32_t a = 0; a < kNumNodeSets; ++a) {
        if ((acceptSeen >> a & 1u) != 0 || !policy.isAcceptQuorum(ballot, NodeSet::fromBits(a))) {
          continue;
        }
        acceptSeen |= 1u << a;
        firstBallot[a] = ballot;
      }
    }
  }
  return std::nullopt;
}

void requireOverlap(const QuorumPolicy& policy) {
  if (const auto violation = findOverlapViolation(policy)) {
    std::ostringstream os;
    os << "unsafe quorum policy '" << policy.name() << "': " << *violation;
    throw UnsafePolicyError(os.str());
  }
}

}  // namespace orbitkv
