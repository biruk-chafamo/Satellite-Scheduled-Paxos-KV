#include "sim/event_loop.h"

#include <algorithm>
#include <utility>

namespace orbitkv {

void EventLoop::at(Time t, Callback fn) {
  heap_.push_back(Event{std::max(t, now_), nextSequence_++, std::move(fn)});
  std::push_heap(heap_.begin(), heap_.end(), later);
}

void EventLoop::runUntil(Time t) {
  while (!heap_.empty() && heap_.front().time <= t) {
    std::pop_heap(heap_.begin(), heap_.end(), later);
    Event event = std::move(heap_.back());
    heap_.pop_back();
    now_ = event.time;
    event.fn();
  }
  now_ = std::max(now_, t);
}

}  // namespace orbitkv
