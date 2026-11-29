#pragma once

#include <array>
#include <map>
#include <memory>
#include <vector>

#include "paxos/acceptor.h"
#include "paxos/learner.h"
#include "paxos/proposer.h"
#include "paxos/quorum.h"
#include "sim/event_loop.h"
#include "sim/network.h"

namespace orbitkv {

// Five bare Paxos nodes: acceptors and learners that keep their state across crashes, plus
// whatever proposers a test starts on them.
class PaxosHarness {
 public:
  struct Decision {
    NodeId proposer;
    Slot slot;
    Op op;
  };

  PaxosHarness(const QuorumPolicy& policy, std::uint64_t seed, NetworkConfig config = {})
      : loop(seed), net(loop, config), policy_(policy) {
    for (NodeId id = 0; id < kNumNodes; ++id) boot(id);
  }

  // Starts a proposer on the node that owns the window's ballots.
  std::shared_ptr<Proposer> propose(Slot slot, WindowId window, Op op) {
    const NodeId id = policy_.proposer({window, 0});
    if (net.isCrashed(id)) return nullptr;
    auto proposer = std::make_shared<Proposer>(
        id, slot, window, std::move(op), policy_, loop, nodes_[id].attempts,
        Proposer::Callbacks{
            .send = [this, id](NodeId to, const Message& m) { net.send(id, to, m); },
            .onDecided =
                [this, id, slot](const Op& d) {
                  decisions.push_back({id, slot, d});
                  nodes_[id].learner->record(slot, d);
                },
            .mayRetry = [this, id, slot] { return !stopWhenKnown || !log(id).contains(slot); },
            .onAbandoned = {}},
        // Two hops is the farthest any node is; a shorter timeout could never hear from everyone.
        ProposerConfig{.phaseTimeout = 2 * net.delay(0, 2) + 20, .maxBackoff = 30});
    nodes_[id].proposers.push_back(proposer);
    proposer->start();
    return proposer;
  }

  void crash(NodeId id) {
    net.crash(id);
    nodes_[id].proposers.clear();
    nodes_[id].acceptor.reset();
    nodes_[id].learner.reset();
  }

  void restart(NodeId id) {
    if (!net.isCrashed(id)) return;
    net.restart(id);
    boot(id);
  }

  const DecidedLog& log(NodeId id) const { return nodes_[id].log; }

  EventLoop loop;
  Network net;
  std::vector<Decision> decisions;
  // Real replicas drop a proposal once they know the slot's outcome. Off by default, so that
  // proposers keep fighting over decided slots and stress agreement.
  bool stopWhenKnown = false;

 private:
  struct Node {
    // Survives a crash.
    AcceptorState disk;
    ProposerState attempts;
    DecidedLog log;
    // Lost in a crash.
    std::unique_ptr<Acceptor> acceptor;
    std::unique_ptr<Learner> learner;
    std::vector<std::shared_ptr<Proposer>> proposers;
  };

  void boot(NodeId id) {
    Node& node = nodes_[id];
    node.acceptor = std::make_unique<Acceptor>(node.disk);
    node.learner = std::make_unique<Learner>(
        id, node.log, loop, [this, id](NodeId to, const Message& m) { net.send(id, to, m); });
    net.attach(id, [this, id](NodeId from, const Message& m) { receive(id, from, m); });
    node.learner->start();
  }

  void receive(NodeId id, NodeId from, const Message& message) {
    Node& node = nodes_[id];
    if (const auto* prepare = std::get_if<Prepare>(&message)) {
      net.send(id, from, node.acceptor->onPrepare(*prepare));
    } else if (const auto* accept = std::get_if<Accept>(&message)) {
      net.send(id, from, node.acceptor->onAccept(*accept));
    } else if (const auto* decided = std::get_if<Decided>(&message)) {
      node.learner->record(decided->slot, decided->op);
    } else if (const auto* catchUp = std::get_if<CatchUp>(&message)) {
      node.learner->onCatchUp(from, *catchUp);
    } else {
      const auto proposers = node.proposers;
      for (const auto& proposer : proposers) proposer->onMessage(from, message);
    }
  }

  const QuorumPolicy& policy_;
  std::array<Node, kNumNodes> nodes_;
};

inline Op putOp(NodeId client, std::int64_t seq, std::string value) {
  return Op{client, seq, OpKind::kPut, "k", std::move(value)};
}

}  // namespace orbitkv
