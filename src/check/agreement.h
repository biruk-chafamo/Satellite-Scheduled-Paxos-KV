#pragma once

#include <map>
#include <vector>

#include "core/types.h"

namespace orbitkv {

// Watches decisions from outside the protocol and remembers every distinct op per slot.
class AgreementMonitor {
 public:
  void record(Slot slot, const Op& op) {
    std::vector<Op>& ops = decided_[slot];
    for (const Op& known : ops) {
      if (known == op) return;
    }
    ops.push_back(op);
  }

  // Slots for which more than one op was decided. Empty means agreement holds.
  std::vector<Slot> divergentSlots() const {
    std::vector<Slot> slots;
    for (const auto& [slot, ops] : decided_) {
      if (ops.size() > 1) slots.push_back(slot);
    }
    return slots;
  }

  const std::map<Slot, std::vector<Op>>& decided() const { return decided_; }

 private:
  std::map<Slot, std::vector<Op>> decided_;
};

}  // namespace orbitkv
