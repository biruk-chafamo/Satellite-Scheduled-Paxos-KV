#pragma once

#include <memory>
#include <vector>

#include "kv/client.h"
#include "kv/cluster.h"

namespace orbitkv {

struct WorkloadConfig {
  int clients = 3;
  int opsPerClient = 20;
  int keys = 3;
  double writeFraction = 0.7;  // Split evenly between Put and Append; the rest are Gets.
  Time maxThinkTime = 100;     // Pause between a client's ops, uniform from 0.
  ClientConfig client = {};
};

// Closed-loop clients issuing random ops from the cluster's seeded generator. Written values
// are unique, so a history shows which write each read saw.
class Workload {
 public:
  // The cluster must outlive the workload.
  Workload(Cluster& cluster, WorkloadConfig config, Client::Observer observer = {});
  Workload(const Workload&) = delete;
  Workload& operator=(const Workload&) = delete;

  int completed() const { return completed_; }
  bool finished() const { return completed_ == config_.clients * config_.opsPerClient; }

 private:
  void issue(Client& client, int remaining);

  Cluster& cluster_;
  const WorkloadConfig config_;
  std::vector<std::unique_ptr<Client>> clients_;
  int nextValue_ = 0;
  int completed_ = 0;
};

}  // namespace orbitkv
