#pragma once

#include <map>
#include <optional>

#include "core/messages.h"
#include "core/types.h"

namespace orbitkv {

// What an acceptor must never forget. Owned by the node's stable storage, outside the
// Acceptor, so it survives a crash.
struct AcceptorState {
  struct PerSlot {
    Ballot promised;
    std::optional<AcceptedValue> accepted;
  };
  std::map<Slot, PerSlot> slots;
};

class Acceptor {
 public:
  explicit Acceptor(AcceptorState& state) : state_(state) {}

  // Promise if the ballot is greater than any promised so far, otherwise Reject.
  Message onPrepare(const Prepare& prepare);
  // Accepted if the ballot is at least the promised one, otherwise Reject.
  Message onAccept(const Accept& accept);

 private:
  AcceptorState& state_;
};

}  // namespace orbitkv
