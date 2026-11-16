#include "kv/cluster.h"

namespace orbitkv {

Cluster::Cluster(Schedule schedule, std::shared_ptr<const QuorumPolicy> policy,
                 ClusterConfig config)
    : schedule_(std::move(schedule)),
      policy_(std::move(policy)),
      replicaConfig_(config.replica),
      loop_(config.seed),
      network_(loop_, config.network),
      faults_(loop_, network_, schedule_, std::move(config.faults)) {
  for (NodeId id = 0; id < kNumNodes; ++id) boot(id);
}

void Cluster::boot(NodeId id) {
  replicas_[id] = std::make_unique<Replica>(
      id, schedule_, *policy_, loop_, network_, storage_[id],
      Replica::Hooks{.currentWindow = [this, id] { return faults_.windowSeenBy(id); },
                     .onDecided = [this](Slot slot, const Op& op) { monitor_.record(slot, op); },
                     .onProposalEnded =
                         [this](const Op& op, const ProposalStats& stats) {
                           ProposalStats& total = stats_[{op.client, op.seq}];
                           total.prepares += stats.prepares;
                           total.accepts += stats.accepts;
                           total.unansweredWait += stats.unansweredWait;
                         }},
      replicaConfig_);
}

void Cluster::crash(NodeId id) {
  network_.crash(id);
  replicas_.at(id).reset();
}

void Cluster::restart(NodeId id) {
  if (replicas_.at(id)) return;
  network_.restart(id);
  boot(id);
}

ProposalStats Cluster::statsFor(NodeId client, std::int64_t seq) const {
  const auto it = stats_.find({client, seq});
  return it == stats_.end() ? ProposalStats{} : it->second;
}

}  // namespace orbitkv
