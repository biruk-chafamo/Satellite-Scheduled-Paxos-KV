#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <ostream>
#include <string>
#include <vector>

#include "core/types.h"
#include "schedule/schedule.h"

namespace orbitkv {

// A set of replicas as a bitmask. There are only 32, so callers can enumerate all of them.
class NodeSet {
 public:
  constexpr NodeSet() = default;
  constexpr NodeSet(std::initializer_list<NodeId> ids) {
    for (NodeId id : ids) add(id);
  }
  static constexpr NodeSet fromBits(std::uint32_t bits) {
    NodeSet set;
    set.bits_ = bits;
    return set;
  }
  static constexpr NodeSet all() { return fromBits((1u << kNumNodes) - 1); }

  constexpr void add(NodeId id) { bits_ |= 1u << id; }
  constexpr std::uint32_t bits() const { return bits_; }
  constexpr int size() const { return std::popcount(bits_); }
  constexpr bool contains(NodeId id) const { return (bits_ >> id & 1u) != 0; }
  constexpr bool includes(NodeSet other) const { return (other.bits_ & ~bits_) == 0; }
  constexpr bool intersects(NodeSet other) const { return (bits_ & other.bits_) != 0; }
  constexpr NodeSet minus(NodeSet other) const { return fromBits(bits_ & ~other.bits_); }

  friend constexpr bool operator==(NodeSet, NodeSet) = default;

 private:
  std::uint32_t bits_ = 0;
};

inline constexpr std::uint32_t kNumNodeSets = 1u << kNumNodes;

std::ostream& operator<<(std::ostream& os, NodeSet set);

// Decides which sets of replicas complete each phase of a ballot. Agreement needs every set
// that satisfies the prepare predicate of a ballot to meet every set that satisfies the accept
// predicate of any earlier ballot. Answers must depend only on the arguments, so that all
// replicas agree on them whatever their clocks say.
class QuorumPolicy {
 public:
  explicit QuorumPolicy(const Schedule& schedule);
  virtual ~QuorumPolicy() = default;

  virtual std::string name() const = 0;
  virtual bool isPrepareQuorum(Ballot ballot, NodeSet promised) const = 0;
  virtual bool isAcceptQuorum(Ballot ballot, NodeSet accepted) const = 0;
  // Which promises are enough once the phase has timed out. The answer is the same as before
  // the timeout for every correct policy; this exists so that UnsafeFallbackPolicy can be
  // expressed, and the overlap verifier checks it like any other prepare quorum.
  virtual bool isPrepareQuorumAfterTimeout(Ballot ballot, NodeSet promised) const {
    return isPrepareQuorum(ballot, promised);
  }
  // Who is asked to accept. Prepare always goes to every node.
  virtual NodeSet acceptTargets(Ballot ballot) const = 0;
  // The owner of the ballot's window, and the only node allowed to use the ballot. This is what
  // keeps ballots unique.
  NodeId proposer(Ballot ballot) const { return owners_.at(ballot.window); }
  WindowId numWindows() const { return static_cast<WindowId>(owners_.size()); }

 private:
  std::vector<NodeId> owners_;
};

// Classic Paxos: any three of five for both phases.
class MajorityPolicy : public QuorumPolicy {
 public:
  using QuorumPolicy::QuorumPolicy;
  std::string name() const override { return "majority"; }
  bool isPrepareQuorum(Ballot, NodeSet promised) const override;
  bool isAcceptQuorum(Ballot, NodeSet accepted) const override;
  NodeSet acceptTargets(Ballot) const override { return NodeSet::all(); }
};

// Flexible Paxos with fixed sizes: any four for prepare meet any two for accept.
class StaticFlexiblePolicy : public QuorumPolicy {
 public:
  using QuorumPolicy::QuorumPolicy;
  std::string name() const override { return "flexible"; }
  bool isPrepareQuorum(Ballot, NodeSet promised) const override { return promised.size() >= 4; }
  bool isAcceptQuorum(Ballot, NodeSet accepted) const override { return accepted.size() >= 2; }
  NodeSet acceptTargets(Ballot) const override { return NodeSet::all(); }
};

// Quorums that follow the orbit. In a window owned by s the accept quorum is exactly s and its
// ring successor, so a write only needs the nearest neighbour. The prepare quorum is the
// smallest set that contains s and a member of every pair earlier windows could have used. Once
// all five pairs have appeared that is {s, s-1, s+2}. Every listed member is required.
class ScheduledPolicy : public QuorumPolicy {
 public:
  explicit ScheduledPolicy(const Schedule& schedule);
  std::string name() const override { return "scheduled"; }
  bool isPrepareQuorum(Ballot ballot, NodeSet promised) const override {
    return promised.includes(prepareQuorum(ballot.window));
  }
  bool isAcceptQuorum(Ballot ballot, NodeSet accepted) const override {
    return accepted.includes(acceptQuorum(ballot.window));
  }
  NodeSet acceptTargets(Ballot ballot) const override { return acceptQuorum(ballot.window); }

  NodeSet prepareQuorum(WindowId window) const { return prepareQuorums_.at(window); }
  NodeSet acceptQuorum(WindowId window) const { return acceptQuorums_.at(window); }

 private:
  std::vector<NodeSet> prepareQuorums_;
  std::vector<NodeSet> acceptQuorums_;
};

// DELIBERATELY WRONG. Uses the scheduled quorums, but when a listed member does not answer it
// settles for any majority of promises. That looks harmless and helps availability, but a
// majority can miss an earlier pair entirely: {2, 3, 4} never hears what {0, 1} accepted.
// Replicas refuse it unless told otherwise.
class UnsafeFallbackPolicy : public ScheduledPolicy {
 public:
  using ScheduledPolicy::ScheduledPolicy;
  std::string name() const override { return "unsafe-fallback"; }
  bool isPrepareQuorumAfterTimeout(Ballot ballot, NodeSet promised) const override;
};

}  // namespace orbitkv
