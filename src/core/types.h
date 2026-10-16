#pragma once

#include <compare>
#include <cstdint>
#include <ostream>
#include <string>

namespace orbitkv {

// Virtual time in milliseconds.
using Time = std::int64_t;

// Replicas are 0..kNumNodes-1. Clients share the address space and use kFirstClientId and up.
using NodeId = int;
using Slot = std::int64_t;
using WindowId = std::int64_t;

inline constexpr int kNumNodes = 5;
inline constexpr NodeId kFirstClientId = 100;

constexpr bool isReplica(NodeId id) {
  return id >= 0 && id < kNumNodes;
}

// Ordered by window first, then by attempt within the window. The default value is the null
// ballot, which is smaller than every ballot a proposer can use.
struct Ballot {
  WindowId window = -1;
  std::int32_t attempt = 0;

  friend auto operator<=>(const Ballot&, const Ballot&) = default;
  bool isNull() const { return window < 0; }
};

enum class OpKind { kPut, kAppend, kGet };

struct Op {
  NodeId client = 0;
  std::int64_t seq = 0;
  OpKind kind = OpKind::kGet;
  std::string key;
  std::string value;

  friend bool operator==(const Op&, const Op&) = default;
};

inline std::ostream& operator<<(std::ostream& os, const Ballot& b) {
  if (b.isNull()) return os << "(none)";
  return os << '(' << b.window << ',' << b.attempt << ')';
}

inline std::ostream& operator<<(std::ostream& os, OpKind kind) {
  switch (kind) {
    case OpKind::kPut:
      return os << "Put";
    case OpKind::kAppend:
      return os << "Append";
    case OpKind::kGet:
      return os << "Get";
  }
  return os << "?";
}

inline std::ostream& operator<<(std::ostream& os, const Op& op) {
  os << op.kind << '[' << op.client << '#' << op.seq << "](" << op.key;
  if (op.kind != OpKind::kGet) os << ", " << op.value;
  return os << ')';
}

}  // namespace orbitkv
