#pragma once

#include <functional>
#include <map>
#include <memory>

#include "core/messages.h"
#include "core/types.h"
#include "sim/event_loop.h"

namespace orbitkv {

struct LearnerConfig {
  Time catchUpInterval = 100;
  int catchUpBatch = 32;  // Most decisions sent in answer to one CatchUp.
};

// The decided slots a node knows. Kept in stable storage by the caller.
using DecidedLog = std::map<Slot, Op>;

// Records decisions and fills gaps from peers. A node cannot tell that it missed the newest
// decision, so it regularly asks for its first unknown slot even when it sees no gap.
class Learner {
 public:
  using Send = std::function<void(NodeId to, const Message&)>;

  // The log and loop must outlive the learner.
  Learner(NodeId self, DecidedLog& log, EventLoop& loop, Send send, LearnerConfig config = {});
  Learner(const Learner&) = delete;
  Learner& operator=(const Learner&) = delete;

  // Begins asking peers for missing slots.
  void start();

  // Returns true if the slot was unknown. The first decision recorded for a slot is final.
  bool record(Slot slot, const Op& op);
  // Reports the decisions this node knows from the requested slot on.
  void onCatchUp(NodeId from, const CatchUp& request);

  // The lowest slot this node has no decision for.
  Slot firstUnknown() const { return firstUnknown_; }
  const DecidedLog& log() const { return log_; }

 private:
  void tick();

  const NodeId self_;
  DecidedLog& log_;
  EventLoop& loop_;
  const Send send_;
  const LearnerConfig config_;
  Slot firstUnknown_ = 0;
  // Timers hold a weak reference, so they do nothing once the learner is gone.
  std::shared_ptr<char> alive_ = std::make_shared<char>();
};

}  // namespace orbitkv
