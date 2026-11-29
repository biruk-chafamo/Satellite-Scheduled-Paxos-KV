#include "paxos/proposer.h"

#include <utility>

#include "sim/random.h"

namespace orbitkv {

Proposer::Proposer(NodeId self, Slot slot, WindowId window, Op op, const QuorumPolicy& policy,
                   EventLoop& loop, ProposerState& state, Callbacks callbacks,
                   ProposerConfig config)
    : self_(self),
      slot_(slot),
      window_(window),
      op_(std::move(op)),
      policy_(policy),
      loop_(loop),
      state_(state),
      callbacks_(std::move(callbacks)),
      config_(config) {}

void Proposer::start() {
  if (phase_ == Phase::kIdle) beginAttempt();
}

void Proposer::cancel() {
  enter(Phase::kDone);
}

void Proposer::enter(Phase phase) {
  phase_ = phase;
  phaseStart_ = loop_.now();
  ++timer_;
}

void Proposer::armTimer(Time delay, void (Proposer::*handler)()) {
  loop_.after(delay, [weak = weak_from_this(), timer = timer_, handler] {
    const auto self = weak.lock();
    if (self && self->timer_ == timer) ((*self).*handler)();
  });
}

void Proposer::beginAttempt() {
  enter(Phase::kPrepare);
  ballot_ = Ballot{window_, state_.nextAttempt[{slot_, window_}]++};
  replied_ = {};
  rejected_ = {};
  highestAccepted_.reset();
  armTimer(config_.phaseTimeout, &Proposer::onTimeout);
  for (NodeId to = 0; to < kNumNodes; ++to) {
    stats_.prepares += to != self_;
    callbacks_.send(to, Prepare{slot_, ballot_});
  }
}

void Proposer::onMessage(NodeId from, const Message& message) {
  const auto isCurrent = [this](const auto& m) { return m.slot == slot_ && m.ballot == ballot_; };
  std::visit(Overloaded{
                 [&](const Promise& m) {
                   if (isCurrent(m) && phase_ == Phase::kPrepare) onPromise(from, m);
                 },
                 [&](const Accepted& m) {
                   if (isCurrent(m) && phase_ == Phase::kAccept) onAccepted(from);
                 },
                 [&](const Reject& m) {
                   if (isCurrent(m)) onReject(from);
                 },
                 [](const auto&) {},
             },
             message);
}

void Proposer::onPromise(NodeId from, const Promise& promise) {
  replied_.add(from);
  if (promise.accepted &&
      (!highestAccepted_ || promise.accepted->ballot > highestAccepted_->ballot)) {
    highestAccepted_ = promise.accepted;
  }
  if (policy_.isPrepareQuorum(ballot_, replied_)) beginAccept();
}

void Proposer::beginAccept() {
  enter(Phase::kAccept);
  // An op may already be decided under the highest accepted ballot, so it has to be kept.
  chosen_ = highestAccepted_ ? highestAccepted_->op : op_;
  replied_ = {};
  armTimer(config_.phaseTimeout, &Proposer::onTimeout);
  const NodeSet targets = policy_.acceptTargets(ballot_);
  for (NodeId to = 0; to < kNumNodes; ++to) {
    if (!targets.contains(to)) continue;
    stats_.accepts += to != self_;
    callbacks_.send(to, Accept{slot_, ballot_, chosen_});
  }
  retryIfHopeless();
}

void Proposer::onAccepted(NodeId from) {
  replied_.add(from);
  if (!policy_.isAcceptQuorum(ballot_, replied_)) return;
  enter(Phase::kDone);
  for (NodeId to = 0; to < kNumNodes; ++to) {
    if (to != self_) callbacks_.send(to, Decided{slot_, chosen_});
  }
  callbacks_.onDecided(chosen_);
}

void Proposer::onReject(NodeId from) {
  rejected_.add(from);
  retryIfHopeless();
}

// One refusal does not matter while the other nodes can still form the quorum. Once they
// cannot, there is no point in waiting for the timeout.
void Proposer::retryIfHopeless() {
  const bool hopeless =
      (phase_ == Phase::kPrepare &&
       !policy_.isPrepareQuorum(ballot_, NodeSet::all().minus(rejected_))) ||
      (phase_ == Phase::kAccept &&
       !policy_.isAcceptQuorum(ballot_, policy_.acceptTargets(ballot_).minus(rejected_)));
  // The random delay keeps duelling proposers from pre-empting each other forever.
  if (hopeless) retryAfter(uniformInt(loop_.rng(), 1, config_.maxBackoff));
}

void Proposer::onTimeout() {
  stats_.unansweredWait += loop_.now() - phaseStart_;
  if (phase_ == Phase::kPrepare && policy_.isPrepareQuorumAfterTimeout(ballot_, replied_)) {
    beginAccept();
  } else {
    retryAfter(0);
  }
}

void Proposer::retryAfter(Time delay) {
  enter(Phase::kBackoff);
  if (callbacks_.mayRetry && !callbacks_.mayRetry()) {
    enter(Phase::kDone);
    if (callbacks_.onAbandoned) callbacks_.onAbandoned();
    return;
  }
  armTimer(delay, &Proposer::beginAttempt);
}

}  // namespace orbitkv
