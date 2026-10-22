#pragma once

#include <cstdint>
#include <functional>
#include <random>
#include <utility>
#include <vector>

#include "core/types.h"

namespace orbitkv {

// Single-threaded discrete event loop with a virtual clock. All randomness in a run comes from
// the one seeded generator here, so a seed fully determines the trace.
class EventLoop {
 public:
  using Callback = std::function<void()>;

  explicit EventLoop(std::uint64_t seed = 0) : rng_(seed) {}
  EventLoop(const EventLoop&) = delete;
  EventLoop& operator=(const EventLoop&) = delete;

  Time now() const { return now_; }

  // Runs fn at virtual time t. Times in the past run at the current time.
  void at(Time t, Callback fn);
  void after(Time dt, Callback fn) { at(now_ + dt, std::move(fn)); }

  // Runs every event due at or before t, then leaves the clock at t.
  void runUntil(Time t);

  std::size_t pending() const { return heap_.size(); }
  std::mt19937_64& rng() { return rng_; }

 private:
  struct Event {
    Time time;
    std::uint64_t sequence;  // Breaks ties so equal-time events run in insertion order.
    Callback fn;
  };
  static bool later(const Event& a, const Event& b) {
    return a.time != b.time ? a.time > b.time : a.sequence > b.sequence;
  }

  Time now_ = 0;
  std::uint64_t nextSequence_ = 0;
  std::vector<Event> heap_;
  std::mt19937_64 rng_;
};

}  // namespace orbitkv
