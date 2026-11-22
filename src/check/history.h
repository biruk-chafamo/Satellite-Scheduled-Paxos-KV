#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "core/types.h"
#include "kv/client.h"
#include "sim/event_loop.h"

namespace orbitkv {

// One client operation as seen from outside the system.
struct Operation {
  Op op;
  std::string output;
  Time invoked = 0;
  std::optional<Time> returned;  // Empty if the client never got an answer.
};

std::ostream& operator<<(std::ostream& os, const Operation& operation);

// Records operations as clients start and finish them.
class History {
 public:
  void invoke(const Op& op, Time now);
  void complete(const Op& op, const std::string& output, Time now);

  // An observer that feeds this history. The history and loop must outlive the client.
  Client::Observer observer(const EventLoop& loop);

  const std::vector<Operation>& operations() const { return operations_; }

 private:
  std::vector<Operation> operations_;
  std::map<std::pair<NodeId, std::int64_t>, std::size_t> index_;
};

}  // namespace orbitkv
