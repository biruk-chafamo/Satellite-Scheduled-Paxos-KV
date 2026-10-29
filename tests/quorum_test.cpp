#include "paxos/quorum.h"

#include <gtest/gtest.h>

#include <sstream>

namespace orbitkv {
namespace {

int membersCountedByHand(std::uint32_t bits) {
  int count = 0;
  for (int i = 0; i < kNumNodes; ++i) count += (bits >> i) & 1;
  return count;
}

TEST(NodeSet, BasicOperations) {
  const NodeSet set{0, 3};
  EXPECT_EQ(set.size(), 2);
  EXPECT_TRUE(set.contains(3));
  EXPECT_FALSE(set.contains(1));
  EXPECT_TRUE(NodeSet::all().includes(set));
  EXPECT_FALSE(set.includes(NodeSet::all()));
  EXPECT_TRUE(set.intersects({3, 4}));
  EXPECT_FALSE(set.intersects({1, 2, 4}));
  EXPECT_EQ(NodeSet::all().minus(set), (NodeSet{1, 2, 4}));
  std::ostringstream os;
  os << set;
  EXPECT_EQ(os.str(), "{0,3}");
}

TEST(MajorityPolicy, PredicatesOnEverySubset) {
  const MajorityPolicy policy;
  for (std::uint32_t bits = 0; bits < kNumNodeSets; ++bits) {
    const NodeSet set = NodeSet::fromBits(bits);
    const bool expected = membersCountedByHand(bits) >= 3;
    for (const Ballot b : {Ballot{0, 0}, Ballot{7, 2}}) {
      EXPECT_EQ(policy.isPrepareQuorum(b, set), expected) << set;
      EXPECT_EQ(policy.isAcceptQuorum(b, set), expected) << set;
    }
  }
}

TEST(MajorityPolicy, AsksEveryoneAndRotatesProposers) {
  const MajorityPolicy policy;
  EXPECT_EQ(policy.acceptTargets({3, 0}), NodeSet::all());
  for (WindowId w = 0; w < 12; ++w) {
    EXPECT_EQ(policy.proposer({w, 0}), w % 5);
    EXPECT_EQ(policy.proposer({w, 9}), w % 5);
  }
}

}  // namespace
}  // namespace orbitkv
