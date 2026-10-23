#include "sim/network.h"

#include <utility>

#include "sim/random.h"

namespace orbitkv {

void Network::send(NodeId from, NodeId to, Message message) {
  if (isCrashed(from)) return;
  if (from == to) {
    loop_.after(0, [this, to, m = std::move(message)] { deliver(to, to, m); });
    return;
  }
  ++sent_[message.index()];
  if (!isLinkUp(from, to) || chance(loop_.rng(), config_.dropProbability)) return;
  loop_.after(delay(from, to), [this, from, to, m = std::move(message)] { deliver(from, to, m); });
}

void Network::deliver(NodeId from, NodeId to, const Message& message) {
  if (isCrashed(to) || !isLinkUp(from, to)) return;
  const auto it = handlers_.find(to);
  if (it == handlers_.end()) return;
  // Copied because the handler may detach or replace itself.
  const Handler handler = it->second;
  handler(from, message);
}

void Network::setLinkUp(NodeId a, NodeId b, bool up) {
  linkDown_.at(a).at(b) = !up;
  linkDown_.at(b).at(a) = !up;
}

bool Network::isLinkUp(NodeId a, NodeId b) const {
  if (a == b || !isReplica(a) || !isReplica(b)) return true;
  return !linkDown_[a][b];
}

bool Network::isCrashed(NodeId id) const {
  const auto it = crashed_.find(id);
  return it != crashed_.end() && it->second;
}

}  // namespace orbitkv
