#pragma once

#include <string>
#include <vector>

#include "check/history.h"

namespace orbitkv {

struct LinearizabilityResult {
  bool ok = true;
  // The first key with no valid order, and its operations.
  std::string key;
  std::vector<Operation> operations;
};

std::ostream& operator<<(std::ostream& os, const LinearizabilityResult& result);

// Looks for an order of the operations that respects real time (an operation that returned
// before another was invoked comes first) and in which every Get returns the current value.
// This is the Wing and Gong search, run separately per key because keys are independent, and
// memoised on the set of remaining operations and the value. Operations that never returned may
// have taken effect at any time after their invocation, or not at all.
LinearizabilityResult checkLinearizability(const std::vector<Operation>& history);

}  // namespace orbitkv
