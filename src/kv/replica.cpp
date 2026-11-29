#include "kv/replica.h"

#include <algorithm>
#include <utility>

#include "check/overlap.h"

namespace orbitkv {

Replica::Replica(NodeId self, const Schedule& schedule, const QuorumPolicy& policy, EventLoop& loop,
                 Network& network, ReplicaStorage& storage, Hooks hooks, ReplicaConfig config)
    : self_(self),
      schedule_(schedule),
      policy_(policy),
      loop_(loop),
      network_(network),
      storage_(storage),
      hooks_(std::move(hooks)),
      config_(config),
      acceptor_(storage.acceptor),
      learner_(
          self, storage.log, loop, [this](NodeId to, const Message& m) { send(to, m); },
          config.learner) {
  if (!config_.allowUnsafePolicy) requireOverlap(policy_);
  applyDecided();
  network_.attach(self_, [this](NodeId from, const Message& m) { receive(from, m); });
  learner_.start();
}

Replica::~Replica() {
  network_.detach(self_);
}

void Replica::receive(NodeId from, const Message& message) {
  std::visit(Overloaded{
                 [&](const Prepare& m) { send(from, acceptor_.onPrepare(m)); },
                 [&](const Accept& m) { send(from, acceptor_.onAccept(m)); },
                 [&](const Decided& m) { learn(m.slot, m.op); },
                 [&](const CatchUp& m) { learner_.onCatchUp(from, m); },
                 [&](const ClientRequest& m) { onClientRequest(m.op); },
                 [&](const auto&) {
                   // Promise, Accepted, Reject. The copy keeps the proposer alive if it finishes.
                   if (const auto proposer = proposer_) proposer->onMessage(from, message);
                 },
             },
             message);
}

void Replica::onClientRequest(const Op& op) {
  if (stateMachine_.isApplied(op.client, op.seq)) {
    // Without a saved reply the client has already moved on and is not waiting for one.
    if (auto reply = stateMachine_.savedReply(op.client, op.seq)) {
      send(op.client, ClientReply{op.client, op.seq, *std::move(reply)});
    }
    return;
  }
  const bool queued = std::any_of(queue_.begin(), queue_.end(), [&](const Op& q) {
    return q.client == op.client && q.seq == op.seq;
  });
  if (!queued) queue_.push_back(op);
  pump();
}

void Replica::redirect(const Op& op) {
  const std::optional<WindowId> window = hooks_.currentWindow();
  const WindowId fallback = loop_.now() < schedule_.end() ? 0 : schedule_.numWindows() - 1;
  send(op.client, Redirect{op.client, op.seq, schedule_.owner(window.value_or(fallback))});
}

void Replica::pump() {
  if (proposer_ || queue_.empty()) return;
  const std::optional<WindowId> window = hooks_.currentWindow();
  if (!window || policy_.proposer({*window, 0}) != self_) {
    for (const Op& op : queue_) redirect(op);
    queue_.clear();
    return;
  }

  proposing_ = queue_.front();
  const Slot slot = learner_.firstUnknown();
  proposer_ = std::make_shared<Proposer>(
      self_, slot, *window, proposing_, policy_, loop_, storage_.proposer,
      Proposer::Callbacks{
          .send = [this](NodeId to, const Message& m) { send(to, m); },
          .onDecided = [this, slot](const Op& decided) { learn(slot, decided); },
          // Past the window's end another node is responsible. What was already sent is
          // harmless: the next owner finds anything that may have been decided.
          .mayRetry = [this, window] { return hooks_.currentWindow() == window; },
          .onAbandoned =
              [this] {
                endProposal();
                pump();
              }},
      config_.proposer);
  proposer_->start();
}

void Replica::endProposal() {
  proposer_->cancel();
  if (hooks_.onProposalEnded) hooks_.onProposalEnded(proposing_, proposer_->stats());
  proposer_ = nullptr;
}

void Replica::learn(Slot slot, const Op& op) {
  if (hooks_.onDecided) hooks_.onDecided(slot, op);
  learner_.record(slot, op);
  // Whether our op or another one won the slot, there is nothing left to propose there.
  if (proposer_ && proposer_->slot() == slot) endProposal();
  applyDecided();
  pump();
}

void Replica::applyDecided() {
  for (; nextToApply_ < learner_.firstUnknown(); ++nextToApply_) {
    const Op& op = learner_.log().at(nextToApply_);
    std::string reply = stateMachine_.apply(op);
    const auto waiting = std::find_if(queue_.begin(), queue_.end(), [&](const Op& q) {
      return q.client == op.client && q.seq == op.seq;
    });
    if (waiting == queue_.end()) continue;
    queue_.erase(waiting);
    send(op.client, ClientReply{op.client, op.seq, std::move(reply)});
  }
}

}  // namespace orbitkv
