#include "paxos/acceptor.h"

namespace orbitkv {

Message Acceptor::onPrepare(const Prepare& prepare) {
  AcceptorState::PerSlot& slot = state_.slots[prepare.slot];
  if (prepare.ballot <= slot.promised) {
    return Reject{prepare.slot, prepare.ballot, slot.promised};
  }
  slot.promised = prepare.ballot;
  return Promise{prepare.slot, prepare.ballot, slot.accepted};
}

Message Acceptor::onAccept(const Accept& accept) {
  AcceptorState::PerSlot& slot = state_.slots[accept.slot];
  if (accept.ballot < slot.promised) {
    return Reject{accept.slot, accept.ballot, slot.promised};
  }
  slot.promised = accept.ballot;
  slot.accepted = AcceptedValue{accept.ballot, accept.op};
  return Accepted{accept.slot, accept.ballot};
}

}  // namespace orbitkv
