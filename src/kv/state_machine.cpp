#include "kv/state_machine.h"

namespace orbitkv {

std::string StateMachine::apply(const Op& op) {
  if (isApplied(op.client, op.seq)) return savedReply(op.client, op.seq).value_or("");

  std::string reply;
  switch (op.kind) {
    case OpKind::kPut:
      data_[op.key] = op.value;
      break;
    case OpKind::kAppend:
      data_[op.key] += op.value;
      break;
    case OpKind::kGet: {
      const auto it = data_.find(op.key);
      if (it != data_.end()) reply = it->second;
      break;
    }
  }
  sessions_[op.client] = Session{op.seq, reply};
  return reply;
}

bool StateMachine::isApplied(NodeId client, std::int64_t seq) const {
  const auto it = sessions_.find(client);
  return it != sessions_.end() && seq <= it->second.lastSeq;
}

std::optional<std::string> StateMachine::savedReply(NodeId client, std::int64_t seq) const {
  const auto it = sessions_.find(client);
  if (it == sessions_.end() || it->second.lastSeq != seq) return std::nullopt;
  return it->second.lastReply;
}

}  // namespace orbitkv
