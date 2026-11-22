#include "kv/replica.h"

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "kv/cluster.h"

namespace orbitkv {
namespace {

constexpr NodeId kAlice = kFirstClientId;
constexpr NodeId kBob = kFirstClientId + 1;

// Talks to the replicas directly, without the client library.
class ReplicaTest : public ::testing::Test {
 protected:
  void build(ClusterConfig config = {}) {
    const Schedule schedule = Schedule::ring(10, 1000);
    cluster = std::make_unique<Cluster>(schedule, std::make_shared<MajorityPolicy>(schedule),
                                        std::move(config));
    for (NodeId c : {kAlice, kBob}) {
      cluster->network().attach(c, [this](NodeId, const Message& m) { inbox.push_back(m); });
    }
  }
  void request(NodeId to, const Op& op) {
    cluster->network().send(op.client, to, ClientRequest{op});
  }
  void runFor(Time t) { cluster->loop().runUntil(cluster->loop().now() + t); }

  std::unique_ptr<Cluster> cluster;
  std::vector<Message> inbox;
};

TEST_F(ReplicaTest, OwnerAppliesTheOpAndReplies) {
  build();
  request(0, {kAlice, 1, OpKind::kPut, "k", "v"});
  runFor(100);
  EXPECT_EQ(inbox, (std::vector<Message>{ClientReply{kAlice, 1, ""}}));
  inbox.clear();
  request(0, {kBob, 1, OpKind::kGet, "k", ""});
  runFor(100);
  EXPECT_EQ(inbox, (std::vector<Message>{ClientReply{kBob, 1, "v"}}));
  EXPECT_EQ(cluster->log(4).size(), 2u);
}

TEST_F(ReplicaTest, NonOwnerRedirectsToTheOwnerItExpects) {
  build();
  request(3, {kAlice, 1, OpKind::kGet, "k", ""});
  runFor(100);
  EXPECT_EQ(inbox, (std::vector<Message>{Redirect{kAlice, 1, 0}}));
  inbox.clear();
  cluster->loop().runUntil(2500);
  request(3, {kAlice, 1, OpKind::kGet, "k", ""});
  runFor(100);
  EXPECT_EQ(inbox, (std::vector<Message>{Redirect{kAlice, 1, 2}}));
  EXPECT_TRUE(cluster->log(0).empty());
}

TEST_F(ReplicaTest, OutsideTheScheduleNobodyProposes) {
  build();
  cluster->loop().runUntil(20000);
  request(0, {kAlice, 1, OpKind::kGet, "k", ""});
  runFor(100);
  EXPECT_EQ(inbox, (std::vector<Message>{Redirect{kAlice, 1, 4}}));
}

TEST_F(ReplicaTest, RepeatedRequestsAreAppliedOnce) {
  build();
  const Op append{kAlice, 1, OpKind::kAppend, "k", "x"};
  request(0, append);
  request(0, append);  // While the first is still in progress.
  runFor(200);
  request(0, append);  // After it finished: answered from the saved reply.
  runFor(200);
  EXPECT_EQ(inbox.size(), 2u);
  EXPECT_EQ(cluster->log(0).size(), 1u);
  inbox.clear();
  request(0, {kBob, 1, OpKind::kGet, "k", ""});
  runFor(200);
  EXPECT_EQ(inbox, (std::vector<Message>{ClientReply{kBob, 1, "x"}}));
}

TEST_F(ReplicaTest, LostSlotIsRetriedInTheNextOne) {
  // Both nodes think they own the moment, and both start on slot 0.
  ClusterConfig config;
  config.faults.skew[1] = 600;
  build(config);
  cluster->loop().runUntil(500);
  request(0, {kAlice, 1, OpKind::kAppend, "k", "a"});
  request(1, {kBob, 1, OpKind::kAppend, "k", "b"});
  runFor(400);
  ASSERT_TRUE(cluster->monitor().divergentSlots().empty());
  EXPECT_EQ(cluster->monitor().decided().size(), 2u);
  EXPECT_EQ(inbox.size(), 2u);
  for (const Message& m : inbox) EXPECT_TRUE(std::holds_alternative<ClientReply>(m)) << m;
  EXPECT_EQ(cluster->log(0), cluster->log(1));
}

TEST_F(ReplicaTest, RequestsStillQueuedAtTheEndOfTheWindowAreRedirected) {
  build();
  for (NodeId peer : {1, 2, 3, 4}) cluster->network().setLinkUp(0, peer, false);
  cluster->loop().runUntil(900);
  request(0, {kAlice, 1, OpKind::kGet, "k", ""});
  request(0, {kBob, 1, OpKind::kGet, "k", ""});
  runFor(300);
  EXPECT_EQ(inbox, (std::vector<Message>{Redirect{kAlice, 1, 1}, Redirect{kBob, 1, 1}}));
}

TEST_F(ReplicaTest, StateIsRebuiltFromTheLogAfterACrash) {
  build();
  request(0, {kAlice, 1, OpKind::kPut, "k", "v"});
  runFor(200);
  const StateMachine before = cluster->replica(2).stateMachine();
  cluster->crash(2);
  runFor(100);
  cluster->restart(2);
  EXPECT_EQ(cluster->replica(2).stateMachine(), before);
}

}  // namespace
}  // namespace orbitkv
