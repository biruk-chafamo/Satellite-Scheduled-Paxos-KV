#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <ostream>
#include <string>

#include "core/types.h"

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
  virtual ~QuorumPolicy() = default;

  virtual std::string name() const = 0;
  virtual bool isPrepareQuorum(Ballot ballot, NodeSet promised) const = 0;
  virtual bool isAcceptQuorum(Ballot ballot, NodeSet accepted) const = 0;
  // Who is asked to accept. Prepare always goes to every node.
  virtual NodeSet acceptTargets(Ballot ballot) const = 0;
  // The only node allowed to use this ballot, which keeps ballots unique.
  virtual NodeId proposer(Ballot ballot) const = 0;
};

// Classic Paxos: any three of five for both phases.
class MajorityPolicy : public QuorumPolicy {
 public:
  std::string name() const override { return "majority"; }
  bool isPrepareQuorum(Ballot, NodeSet promised) const override;
  bool isAcceptQuorum(Ballot, NodeSet accepted) const override;
  NodeSet acceptTargets(Ballot) const override { return NodeSet::all(); }
  NodeId proposer(Ballot ballot) const override {
    return static_cast<NodeId>(ballot.window % kNumNodes);
  }
};

}  // namespace orbitkv
