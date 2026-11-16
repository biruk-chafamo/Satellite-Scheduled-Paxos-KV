#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <utility>

#include "check/agreement.h"
#include "kv/replica.h"
#include "paxos/quorum.h"
#include "schedule/schedule.h"
#include "sim/event_loop.h"
#include "sim/faults.h"
#include "sim/network.h"

namespace orbitkv {

struct ClusterConfig {
  std::uint64_t seed = 0;
  NetworkConfig network;
  FaultPlan faults;
  ReplicaConfig replica;
};

// Five replicas on a simulated network, with their stable storage and an outside observer.
class Cluster {
 public:
  Cluster(Schedule schedule, std::shared_ptr<const QuorumPolicy> policy, ClusterConfig config = {});

  // A crash discards the replica object; a restart builds a new one from its storage.
  void crash(NodeId id);
  void restart(NodeId id);

  const Schedule& schedule() const { return schedule_; }
  EventLoop& loop() { return loop_; }
  Network& network() { return network_; }
  const Replica& replica(NodeId id) const { return *replicas_.at(id); }
  const DecidedLog& log(NodeId id) const { return storage_.at(id).log; }

  // Every decision any node announced or learned.
  const AgreementMonitor& monitor() const { return monitor_; }
  // Protocol cost of one client op, summed over all proposals made for it.
  ProposalStats statsFor(NodeId client, std::int64_t seq) const;

 private:
  void boot(NodeId id);

  const Schedule schedule_;
  const std::shared_ptr<const QuorumPolicy> policy_;
  const ReplicaConfig replicaConfig_;
  EventLoop loop_;
  Network network_;
  Faults faults_;
  AgreementMonitor monitor_;
  std::map<std::pair<NodeId, std::int64_t>, ProposalStats> stats_;
  std::array<ReplicaStorage, kNumNodes> storage_;
  std::array<std::unique_ptr<Replica>, kNumNodes> replicas_;
};

}  // namespace orbitkv
