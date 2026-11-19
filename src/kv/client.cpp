#include "kv/client.h"

#include <algorithm>
#include <utility>

namespace orbitkv {

Client::Client(NodeId id, const Schedule& schedule, EventLoop& loop, Network& network,
               Observer observer, ClientConfig config)
    : id_(id),
      schedule_(schedule),
      loop_(loop),
      network_(network),
      observer_(std::move(observer)),
      config_(config) {
  network_.attach(id_, [this](NodeId, const Message& m) { receive(m); });
}

void Client::put(std::string key, std::string value, Done done) {
  submit(OpKind::kPut, std::move(key), std::move(value), std::move(done));
}

void Client::append(std::string key, std::string value, Done done) {
  submit(OpKind::kAppend, std::move(key), std::move(value), std::move(done));
}

void Client::get(std::string key, Done done) {
  submit(OpKind::kGet, std::move(key), "", std::move(done));
}

void Client::submit(OpKind kind, std::string key, std::string value, Done done) {
  queue_.push_back({Op{id_, nextSeq_++, kind, std::move(key), std::move(value)}, std::move(done)});
  if (queue_.size() == 1) beginNext();
}

void Client::beginNext() {
  redirects_ = 0;
  if (observer_.onInvoke) observer_.onInvoke(queue_.front().op);
  sendTo(scheduledOwner());
}

NodeId Client::scheduledOwner() const {
  return schedule_.owner(schedule_.windowAt(loop_.now()).value_or(schedule_.numWindows() - 1));
}

void Client::sendTo(NodeId node) {
  network_.send(id_, node, ClientRequest{queue_.front().op});
  schedule(config_.timeout, [this] {
    redirects_ = 0;
    sendTo(scheduledOwner());
  });
}

void Client::schedule(Time delay, std::function<void()> fn) {
  loop_.after(delay, [this, timer = ++timer_, fn = std::move(fn)] {
    if (timer == timer_) fn();
  });
}

void Client::receive(const Message& message) {
  if (queue_.empty()) return;
  const std::int64_t current = queue_.front().op.seq;
  if (const auto* redirect = std::get_if<Redirect>(&message);
      redirect && redirect->seq == current) {
    // Around a window change two nodes can each name the other, so slow down as it repeats.
    const Time pause = std::min(config_.redirectPause * redirects_++, config_.maxRedirectPause);
    schedule(pause, [this, owner = redirect->owner] { sendTo(owner); });
  } else if (const auto* reply = std::get_if<ClientReply>(&message);
             reply && reply->seq == current) {
    ++timer_;
    const Pending finished = std::move(queue_.front());
    queue_.pop_front();
    if (observer_.onReturn) observer_.onReturn(finished.op, reply->value);
    // Started before the callback, which may submit more ops.
    if (!queue_.empty()) beginNext();
    if (finished.done) finished.done(reply->value);
  }
}

}  // namespace orbitkv
