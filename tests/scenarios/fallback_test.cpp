// Why a proposer must never replace its scheduled prepare quorum with some other majority.
// To watch it happen: ctest --test-dir build -R FallbackDemo -V

#include <gtest/gtest.h>

#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "check/history.h"
#include "check/linearizability.h"
#include "check/overlap.h"
#include "kv/client.h"
#include "kv/cluster.h"

namespace orbitkv {
namespace {

constexpr Time kWindow = 1000;
constexpr Time kHealed = 2600;

// Nodes 0 and 1 are cut off from 2, 3 and 4 until partway through window 2.
Schedule splitSchedule() {
  std::vector<Outage> outages;
  for (NodeId a : {0, 1}) {
    for (NodeId b : {2, 3, 4}) outages.push_back({a, b, 0, kHealed});
  }
  return Schedule(Schedule::ring(10, kWindow).windows(), outages);
}

struct Script {
  template <class Policy>
  static std::unique_ptr<Script> run() {
    auto script = std::make_unique<Script>(std::make_shared<Policy>(splitSchedule()));
    script->play();
    return script;
  }

  explicit Script(std::shared_ptr<const QuorumPolicy> policy)
      : cluster(splitSchedule(), policy, unsafeConfig()) {}

  static ClusterConfig unsafeConfig() {
    ClusterConfig config;
    config.replica.allowUnsafePolicy = true;
    return config;
  }

  void play() {
    std::ostream& out = std::cout;
    EventLoop& loop = cluster.loop();
    // Window 0, owner 0: accepted by {0, 1}, which is all this window needs.
    alice.put("k", "X", [&](const auto&) {
      out << "  t=" << loop.now() << "  owner 0 tells Alice that Put(k, X) is done\n";
    });
    // Window 2, owner 2: the prepare quorum is {2, 1}, and 1 is unreachable.
    loop.at(2 * kWindow + 100, [&] {
      bob.append("k", "Y", [&](const auto&) {
        appendDone = loop.now();
        out << "  t=" << loop.now() << "  owner 2 tells Bob that Append(k, Y) is done\n";
      });
      bob.get("k", [&](const std::string& value) {
        read = value;
        out << "  t=" << loop.now() << "  Bob reads k = \"" << value << "\"\n";
      });
    });
    loop.runUntil(6 * kWindow);
    for (const auto& [slot, ops] : cluster.monitor().decided()) {
      out << "  slot " << slot << " decided:";
      for (const Op& op : ops) out << "  " << op;
      out << '\n';
    }
  }

  History history;
  Cluster cluster;
  Client alice{kFirstClientId, cluster.schedule(), cluster.loop(), cluster.network(),
               history.observer(cluster.loop())};
  Client bob{kFirstClientId + 1, cluster.schedule(), cluster.loop(), cluster.network(),
             history.observer(cluster.loop())};
  Time appendDone = 0;
  std::string read;
};

TEST(FallbackDemo, FallingBackToAnyMajorityDecidesTwoOpsForOneSlot) {
  std::cout << "Unsafe fallback, nodes {0,1} cut off from {2,3,4} until t=" << kHealed << ":\n";
  const auto script = Script::run<UnsafeFallbackPolicy>();

  EXPECT_LT(script->appendDone, kHealed);  // It did not wait, which is the temptation.
  const auto& decided = script->cluster.monitor().decided().at(0);
  ASSERT_EQ(decided.size(), 2u);
  EXPECT_EQ(decided[0].value, "X");
  EXPECT_EQ(decided[1].value, "Y");
  // The clients can tell: Alice's completed write is gone.
  EXPECT_EQ(script->read, "Y");
  const auto result = checkLinearizability(script->history.operations());
  EXPECT_FALSE(result.ok);
  std::cout << "  " << result << '\n';
}

TEST(FallbackDemo, WaitingForTheScheduledQuorumStaysCorrect) {
  std::cout << "Scheduled quorums, same outage:\n";
  const auto script = Script::run<ScheduledPolicy>();

  EXPECT_GE(script->appendDone, kHealed);  // The price of safety is waiting out the outage.
  EXPECT_TRUE(script->cluster.monitor().divergentSlots().empty());
  EXPECT_EQ(script->read, "XY");
  const auto result = checkLinearizability(script->history.operations());
  EXPECT_TRUE(result.ok) << result;
  std::cout << "  " << result << '\n';
}

TEST(Fallback, ReplicasRefuseItByDefault) {
  const Schedule schedule = splitSchedule();
  EXPECT_THROW(Cluster(schedule, std::make_shared<UnsafeFallbackPolicy>(schedule)),
               UnsafePolicyError);
}

}  // namespace
}  // namespace orbitkv
