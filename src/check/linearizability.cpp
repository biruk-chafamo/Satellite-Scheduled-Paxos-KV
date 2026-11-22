#include "check/linearizability.h"

#include <algorithm>
#include <limits>
#include <map>
#include <unordered_set>
#include <utility>

namespace orbitkv {
namespace {

class KeySearch {
 public:
  explicit KeySearch(std::vector<Operation> operations)
      : operations_(std::move(operations)), remaining_(operations_.size(), '1') {
    std::sort(operations_.begin(), operations_.end(),
              [](const Operation& a, const Operation& b) { return a.invoked < b.invoked; });
    for (const Operation& o : operations_) mustPlace_ += o.returned.has_value();
  }

  bool run() { return search(""); }

 private:
  // Tries to order the remaining operations, starting from the given value of the key.
  bool search(const std::string& value) {
    if (mustPlace_ == 0) return true;  // Whatever is left never returned: it can be dropped.
    if (!visited_.insert(remaining_ + value).second) return false;

    // Only an operation invoked before every remaining one has returned can come next.
    Time firstReturn = std::numeric_limits<Time>::max();
    for (std::size_t i = 0; i < operations_.size(); ++i) {
      if (remaining_[i] == '1' && operations_[i].returned) {
        firstReturn = std::min(firstReturn, *operations_[i].returned);
      }
    }
    for (std::size_t i = 0; i < operations_.size() && operations_[i].invoked <= firstReturn; ++i) {
      if (remaining_[i] != '1') continue;
      const Operation& next = operations_[i];
      if (next.op.kind == OpKind::kGet && (!next.returned || next.output != value)) continue;

      remaining_[i] = '0';
      mustPlace_ -= next.returned.has_value();
      if (search(valueAfter(next.op, value))) return true;
      remaining_[i] = '1';
      mustPlace_ += next.returned.has_value();
    }
    return false;
  }

  static std::string valueAfter(const Op& op, const std::string& value) {
    switch (op.kind) {
      case OpKind::kPut:
        return op.value;
      case OpKind::kAppend:
        return value + op.value;
      case OpKind::kGet:
        break;
    }
    return value;
  }

  std::vector<Operation> operations_;
  std::string remaining_;      // One '0' or '1' per operation.
  std::size_t mustPlace_ = 0;  // Remaining operations that must be placed.
  // Fixed-length remaining_ followed by the value, so the pair is unambiguous.
  std::unordered_set<std::string> visited_;
};

}  // namespace

std::ostream& operator<<(std::ostream& os, const LinearizabilityResult& result) {
  if (result.ok) return os << "linearizable";
  os << "not linearizable on key " << result.key;
  for (const Operation& operation : result.operations) os << "\n  " << operation;
  return os;
}

LinearizabilityResult checkLinearizability(const std::vector<Operation>& history) {
  std::map<std::string, std::vector<Operation>> byKey;
  for (const Operation& operation : history) byKey[operation.op.key].push_back(operation);
  for (auto& [key, operations] : byKey) {
    if (!KeySearch(operations).run()) return {false, key, std::move(operations)};
  }
  return {};
}

}  // namespace orbitkv
