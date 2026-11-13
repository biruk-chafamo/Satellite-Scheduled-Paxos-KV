#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "core/types.h"

namespace orbitkv {

// The key-value map plus, for each client, its latest op and reply. A client has one op
// outstanding at a time, so remembering the latest is enough to recognise every repeat.
class StateMachine {
 public:
  // Applies an op and returns its reply: the value for Get, empty for writes. An op that was
  // already applied changes nothing and gets the saved reply.
  std::string apply(const Op& op);

  bool isApplied(NodeId client, std::int64_t seq) const;
  // The reply to the client's latest applied op, if that is the op asked about.
  std::optional<std::string> savedReply(NodeId client, std::int64_t seq) const;

  friend bool operator==(const StateMachine&, const StateMachine&) = default;

 private:
  struct Session {
    std::int64_t lastSeq = 0;
    std::string lastReply;
    friend bool operator==(const Session&, const Session&) = default;
  };

  std::map<std::string, std::string> data_;
  std::map<NodeId, Session> sessions_;
};

}  // namespace orbitkv
