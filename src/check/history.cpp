#include "check/history.h"

namespace orbitkv {

std::ostream& operator<<(std::ostream& os, const Operation& operation) {
  os << '[' << operation.invoked << ", ";
  if (operation.returned) {
    os << *operation.returned;
  } else {
    os << "?";
  }
  os << "] " << operation.op;
  if (operation.op.kind == OpKind::kGet && operation.returned) {
    os << " -> \"" << operation.output << '"';
  }
  return os;
}

void History::invoke(const Op& op, Time now) {
  index_[{op.client, op.seq}] = operations_.size();
  operations_.push_back({op, "", now, std::nullopt});
}

void History::complete(const Op& op, const std::string& output, Time now) {
  Operation& operation = operations_.at(index_.at({op.client, op.seq}));
  operation.output = output;
  operation.returned = now;
}

Client::Observer History::observer(const EventLoop& loop) {
  return {.onInvoke = [this, &loop](const Op& op) { invoke(op, loop.now()); },
          .onReturn = [this, &loop](const Op& op,
                                    const std::string& reply) { complete(op, reply, loop.now()); }};
}

}  // namespace orbitkv
