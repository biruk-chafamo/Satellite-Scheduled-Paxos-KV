#include "kv/client.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "kv/cluster.h"
#include "kv/workload.h"

namespace orbitkv {
namespace {

std::shared_ptr<const QuorumPolicy> majority() {
  return std::make_shared<MajorityPolicy>(Schedule::ring(20, 1000));
}

TEST(Client, RunsQueuedOpsInOrder) {
  Cluster cluster(Schedule::ring(5, 1000), majority());
  Client client(kFirstClientId, cluster.schedule(), cluster.loop(), cluster.network());
  std::string seen;
  client.put("k", "a");
  client.append("k", "b");
  client.get("k", [&](const std::string& v) { seen = v; });
  cluster.loop().runUntil(1000);
  EXPECT_EQ(seen, "ab");
  EXPECT_TRUE(client.idle());
  EXPECT_EQ(cluster.network().sent<Redirect>(), 0u);
}

TEST(Client, FollowsRedirectsWhenTheOwnerIsLate) {
  ClusterConfig config;
  config.faults.lateStart[1] = 300;
  Cluster cluster(Schedule::ring(5, 1000), majority(), config);
  Client client(kFirstClientId, cluster.schedule(), cluster.loop(), cluster.network());
  cluster.loop().runUntil(1000);
  Time doneAt = 0;
  client.put("k", "a", [&](const auto&) { doneAt = cluster.loop().now(); });
  cluster.loop().runUntil(2000);
  EXPECT_GT(cluster.network().sent<Redirect>(), 0u);
  EXPECT_GE(doneAt, 1300);
  EXPECT_LT(doneAt, 1500);
}

TEST(Client, ResendsToTheNextOwnerWhenTheFirstIsCrashed) {
  Cluster cluster(Schedule::ring(5, 1000), majority());
  cluster.crash(0);
  Client client(kFirstClientId, cluster.schedule(), cluster.loop(), cluster.network());
  bool done = false;
  client.put("k", "a", [&](const auto&) { done = true; });
  cluster.loop().runUntil(1000);
  EXPECT_FALSE(done);
  cluster.loop().runUntil(1400);
  EXPECT_TRUE(done);
}

// Each client appends to one shared key and to its own key. Every append has to show up exactly
// once, in the client's order, although drops force many resends.
TEST(Client, ConcurrentClientsFinishCorrectlyAcrossFiveWindowsWithDrops) {
  constexpr int kClients = 4, kAppends = 8;
  for (std::uint64_t seed = 0; seed < 20; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed));
    ClusterConfig config;
    config.seed = seed;
    config.network.dropProbability = 0.1;
    Cluster cluster(Schedule::ring(20, 1000), majority(), config);
    std::vector<std::unique_ptr<Client>> clients;
    for (int c = 0; c < kClients; ++c) {
      clients.push_back(std::make_unique<Client>(kFirstClientId + c, cluster.schedule(),
                                                 cluster.loop(), cluster.network()));
      const std::string name(1, static_cast<char>('a' + c));
      for (int i = 0; i < kAppends; ++i) {
        cluster.loop().at(i * 600, [&clients, c, name, i] {
          clients[c]->append("shared", name + std::to_string(i));
          clients[c]->append(name, std::to_string(i));
        });
      }
    }
    cluster.loop().runUntil(15000);
    std::string shared;
    std::vector<std::string> own(kClients);
    for (int c = 0; c < kClients; ++c) {
      ASSERT_TRUE(clients[c]->idle());
      clients[c]->get(std::string(1, static_cast<char>('a' + c)),
                      [&own, c](const std::string& v) { own[c] = v; });
    }
    clients[0]->get("shared", [&](const std::string& v) { shared = v; });
    cluster.loop().runUntil(20000);

    EXPECT_EQ(shared.size(), 2u * kClients * kAppends);
    for (int c = 0; c < kClients; ++c) {
      EXPECT_EQ(own[c], "01234567");
      std::string mine;
      for (std::size_t i = 0; i + 1 < shared.size(); i += 2) {
        if (shared[i] == 'a' + c) mine += shared[i + 1];
      }
      EXPECT_EQ(mine, "01234567");
    }
  }
}

TEST(Workload, FinishesAndIsReproducible) {
  const auto run = [](std::uint64_t seed) {
    ClusterConfig config;
    config.seed = seed;
    config.network.dropProbability = 0.05;
    Cluster cluster(Schedule::ring(20, 1000), majority(), config);
    Workload workload(cluster, {});
    cluster.loop().runUntil(20000);
    EXPECT_TRUE(workload.finished());
    return cluster.log(0);
  };
  EXPECT_EQ(run(3), run(3));
  EXPECT_NE(run(3), run(4));
}

}  // namespace
}  // namespace orbitkv
