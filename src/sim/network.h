#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "core/messages.h"
#include "core/types.h"
#include "sim/event_loop.h"

namespace orbitkv {

struct NetworkConfig {
  Time baseDelay = 5;
  Time perHopDelay = 5;
  double dropProbability = 0;
};

// Hops between two satellites on the ring. Clients count as adjacent to every satellite.
constexpr int ringDistance(NodeId i, NodeId j) {
  if (!isReplica(i) || !isReplica(j)) return 0;
  const int direct = i > j ? i - j : j - i;
  return direct < kNumNodes - direct ? direct : kNumNodes - direct;
}

// Delivers messages with a delay of baseDelay + perHopDelay * ringDistance. A message is lost
// if it is dropped at random, if its link is down when it is sent or when it would arrive, or
// if either end is crashed at that end's moment. A node's messages to itself never touch the
// network: they arrive at the current time, are never lost, and are not counted.
class Network {
 public:
  using Handler = std::function<void(NodeId from, const Message&)>;

  Network(EventLoop& loop, NetworkConfig config) : loop_(loop), config_(config) {}

  void attach(NodeId id, Handler handler) { handlers_[id] = std::move(handler); }
  void detach(NodeId id) { handlers_.erase(id); }

  void send(NodeId from, NodeId to, Message message);

  // Links between replicas, in both directions. Client links are always up.
  void setLinkUp(NodeId a, NodeId b, bool up);
  bool isLinkUp(NodeId a, NodeId b) const;

  void crash(NodeId id) { crashed_[id] = true; }
  void restart(NodeId id) { crashed_[id] = false; }
  bool isCrashed(NodeId id) const;

  Time delay(NodeId from, NodeId to) const {
    return config_.baseDelay + config_.perHopDelay * ringDistance(from, to);
  }

  // Messages sent, by type, including those later lost.
  template <class M>
  std::uint64_t sent() const {
    return sent_[Message(M{}).index()];
  }

 private:
  void deliver(NodeId from, NodeId to, const Message& message);

  EventLoop& loop_;
  NetworkConfig config_;
  std::map<NodeId, Handler> handlers_;
  std::map<NodeId, bool> crashed_;
  std::array<std::array<bool, kNumNodes>, kNumNodes> linkDown_{};
  std::array<std::uint64_t, kNumMessageTypes> sent_{};
};

}  // namespace orbitkv
