#pragma once

#include <deque>
#include <functional>
#include <string>

#include "core/messages.h"
#include "core/types.h"
#include "schedule/schedule.h"
#include "sim/event_loop.h"
#include "sim/network.h"

namespace orbitkv {

struct ClientConfig {
  Time timeout = 200;       // Resend if there is no answer by then.
  Time redirectPause = 10;  // Added before following each redirect after the first.
  Time maxRedirectPause = 50;
};

// Sends one op at a time to the node the schedule names as owner. Repeats keep their sequence
// number, so an op takes effect once however often it is sent.
class Client {
 public:
  using Done = std::function<void(const std::string& reply)>;

  struct Observer {
    std::function<void(const Op&)> onInvoke;
    std::function<void(const Op&, const std::string& reply)> onReturn;
  };

  // Everything passed by reference must outlive the client, and the client must outlive the
  // events it has scheduled on the loop.
  Client(NodeId id, const Schedule& schedule, EventLoop& loop, Network& network,
         Observer observer = {}, ClientConfig config = {});
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  // Queues an op. Ops run in order, each starting when the previous one has returned.
  void put(std::string key, std::string value, Done done = {});
  void append(std::string key, std::string value, Done done = {});
  void get(std::string key, Done done);
  void submit(OpKind kind, std::string key, std::string value, Done done = {});

  NodeId id() const { return id_; }
  bool idle() const { return queue_.empty(); }

 private:
  struct Pending {
    Op op;
    Done done;
  };

  void beginNext();
  void sendTo(NodeId node);
  NodeId scheduledOwner() const;
  void receive(const Message& message);
  void schedule(Time delay, std::function<void()> fn);

  const NodeId id_;
  const Schedule& schedule_;
  EventLoop& loop_;
  Network& network_;
  const Observer observer_;
  const ClientConfig config_;

  std::int64_t nextSeq_ = 1;
  std::deque<Pending> queue_;  // The front is in progress.
  int redirects_ = 0;
  std::uint64_t timer_ = 0;  // Bumped whenever a new timer replaces the old one.
};

}  // namespace orbitkv
