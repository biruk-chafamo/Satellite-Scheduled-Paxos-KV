#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <optional>

#include "core/messages.h"
#include "core/types.h"
#include "kv/state_machine.h"
#include "paxos/acceptor.h"
#include "paxos/learner.h"
#include "paxos/proposer.h"
#include "paxos/quorum.h"
#include "schedule/schedule.h"
#include "sim/event_loop.h"
#include "sim/network.h"

namespace orbitkv {

// Everything a replica keeps across a crash. The key-value state is rebuilt from the log.
struct ReplicaStorage {
  AcceptorState acceptor;
  ProposerState proposer;
  DecidedLog log;
};

struct ReplicaConfig {
  ProposerConfig proposer;
  LearnerConfig learner;
  // Skips the overlap check at startup. Only for demonstrating what goes wrong without it.
  bool allowUnsafePolicy = false;
};

// One satellite: acceptor, learner, state machine and, while it owns the window by its own
// clock, proposer. It works on one slot at a time, always the first it has no decision for.
class Replica {
 public:
  struct Hooks {
    // The window according to this node's clock.
    std::function<std::optional<WindowId>()> currentWindow;
    // Observers for tests and benchmarks. Optional.
    std::function<void(Slot, const Op&)> onDecided;
    std::function<void(const Op&, const ProposalStats&)> onProposalEnded;
  };

  // Everything passed by reference must outlive the replica. Throws UnsafePolicyError if the
  // policy's quorums do not overlap, unless the config allows it.
  Replica(NodeId self, const Schedule& schedule, const QuorumPolicy& policy, EventLoop& loop,
          Network& network, ReplicaStorage& storage, Hooks hooks, ReplicaConfig config = {});
  ~Replica();
  Replica(const Replica&) = delete;
  Replica& operator=(const Replica&) = delete;

  const StateMachine& stateMachine() const { return stateMachine_; }

 private:
  void receive(NodeId from, const Message& message);
  void onClientRequest(const Op& op);
  void redirect(const Op& op);
  // Proposes the oldest queued op, unless a proposal is already running.
  void pump();
  void endProposal();
  void learn(Slot slot, const Op& op);
  void applyDecided();

  void send(NodeId to, Message message) { network_.send(self_, to, std::move(message)); }

  const NodeId self_;
  const Schedule& schedule_;
  const QuorumPolicy& policy_;
  EventLoop& loop_;
  Network& network_;
  ReplicaStorage& storage_;
  const Hooks hooks_;
  const ReplicaConfig config_;

  Acceptor acceptor_;
  Learner learner_;
  StateMachine stateMachine_;
  Slot nextToApply_ = 0;
  std::deque<Op> queue_;                // Client ops waiting to be applied.
  std::shared_ptr<Proposer> proposer_;  // Working for proposing_, or null.
  Op proposing_;
};

}  // namespace orbitkv
