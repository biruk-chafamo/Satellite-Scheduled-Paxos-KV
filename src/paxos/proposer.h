#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "core/messages.h"
#include "core/types.h"
#include "paxos/quorum.h"
#include "sim/event_loop.h"

namespace orbitkv {

struct ProposerConfig {
  Time phaseTimeout = 50;  // Should exceed the longest round trip.
  Time maxBackoff = 30;    // After losing to a higher ballot, wait a random time up to this.
};

// The next unused attempt per (slot, window). Must survive a crash: reusing a ballot for a
// different op would break agreement.
struct ProposerState {
  std::map<std::pair<Slot, WindowId>, std::int32_t> nextAttempt;
};

struct ProposalStats {
  std::int64_t prepares = 0;  // Messages sent to other nodes.
  std::int64_t accepts = 0;
  // Time in phases that ended with needed quorum members still silent.
  Time unansweredWait = 0;
};

// Runs Paxos for one slot in the ballots of one window until an op is decided. Phase 1 asks
// every node and phase 2 asks the policy's accept targets. If a phase cannot complete, the
// proposer starts over with its next attempt; it never settles for a different quorum.
class Proposer : public std::enable_shared_from_this<Proposer> {
 public:
  struct Callbacks {
    std::function<void(NodeId to, const Message&)> send;
    // The op decided for the slot, which may not be the one proposed. Called at most once,
    // after the other nodes have been sent Decided.
    std::function<void(const Op&)> onDecided;
    // Asked before each retry; returning false abandons the slot. Optional.
    std::function<bool()> mayRetry;
    std::function<void()> onAbandoned;
  };

  // The policy, loop and state must outlive the proposer. Create with std::make_shared.
  Proposer(NodeId self, Slot slot, WindowId window, Op op, const QuorumPolicy& policy,
           EventLoop& loop, ProposerState& state, Callbacks callbacks, ProposerConfig config = {});

  void start();
  // Handles Promise, Accepted and Reject; ignores replies to other slots or older ballots.
  void onMessage(NodeId from, const Message& message);
  // Stops without a result. Safe at any time: the slot may or may not end up decided.
  void cancel();

  Slot slot() const { return slot_; }
  Ballot ballot() const { return ballot_; }
  const ProposalStats& stats() const { return stats_; }

 private:
  enum class Phase { kIdle, kPrepare, kAccept, kBackoff, kDone };

  void beginAttempt();
  void onPromise(NodeId from, const Promise& promise);
  void beginAccept();
  void onAccepted(NodeId from);
  void onReject(NodeId from);
  void retryIfHopeless();
  void onTimeout();
  void retryAfter(Time delay);
  void enter(Phase phase);
  void armTimer(Time delay, void (Proposer::*handler)());

  const NodeId self_;
  const Slot slot_;
  const WindowId window_;
  const Op op_;
  const QuorumPolicy& policy_;
  EventLoop& loop_;
  ProposerState& state_;
  const Callbacks callbacks_;
  const ProposerConfig config_;

  Phase phase_ = Phase::kIdle;
  Time phaseStart_ = 0;
  std::uint64_t timer_ = 0;  // Bumped on every phase change so stale timers do nothing.
  Ballot ballot_;
  NodeSet replied_;   // Promised or accepted in the current phase.
  NodeSet rejected_;  // Refused the current ballot; they will not change their minds.
  std::optional<AcceptedValue> highestAccepted_;
  Op chosen_;
  ProposalStats stats_;
};

}  // namespace orbitkv
