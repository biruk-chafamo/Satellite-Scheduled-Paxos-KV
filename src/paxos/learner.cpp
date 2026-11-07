#include "paxos/learner.h"

#include <utility>

namespace orbitkv {

Learner::Learner(NodeId self, DecidedLog& log, EventLoop& loop, Send send, LearnerConfig config)
    : self_(self), log_(log), loop_(loop), send_(std::move(send)), config_(config) {
  while (log_.contains(firstUnknown_)) ++firstUnknown_;
}

void Learner::start() {
  tick();
}

void Learner::tick() {
  for (NodeId peer = 0; peer < kNumNodes; ++peer) {
    if (peer != self_) send_(peer, CatchUp{firstUnknown_});
  }
  loop_.after(config_.catchUpInterval, [this, alive = std::weak_ptr<char>(alive_)] {
    if (!alive.expired()) tick();
  });
}

bool Learner::record(Slot slot, const Op& op) {
  const bool isNew = log_.emplace(slot, op).second;
  while (log_.contains(firstUnknown_)) ++firstUnknown_;
  return isNew;
}

void Learner::onCatchUp(NodeId from, const CatchUp& request) {
  int remaining = config_.catchUpBatch;
  for (auto it = log_.lower_bound(request.slot); it != log_.end() && remaining > 0; ++it) {
    send_(from, Decided{it->first, it->second});
    --remaining;
  }
}

}  // namespace orbitkv
