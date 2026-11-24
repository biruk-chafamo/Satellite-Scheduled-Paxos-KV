#pragma once

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <ostream>
#include <string>

#include "paxos/quorum.h"
#include "schedule/schedule.h"

namespace orbitkv {

// A policy the randomized suites run against, with a name usable in test names.
struct NamedPolicy {
  std::string name;
  std::function<std::shared_ptr<const QuorumPolicy>(const Schedule&)> make;
};

inline void PrintTo(const NamedPolicy& policy, std::ostream* os) {
  *os << policy.name;
}

template <class Policy>
NamedPolicy namedPolicy(std::string name) {
  return {std::move(name), [](const Schedule& s) { return std::make_shared<Policy>(s); }};
}

inline auto safePolicies() {
  return ::testing::Values(namedPolicy<MajorityPolicy>("Majority"),
                           namedPolicy<StaticFlexiblePolicy>("StaticFlexible"),
                           namedPolicy<ScheduledPolicy>("Scheduled"));
}

}  // namespace orbitkv
