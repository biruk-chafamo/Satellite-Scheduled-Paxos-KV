#include "kv/workload.h"

#include <string>
#include <utility>

#include "sim/random.h"

namespace orbitkv {

Workload::Workload(Cluster& cluster, WorkloadConfig config, Client::Observer observer)
    : cluster_(cluster), config_(config) {
  for (int c = 0; c < config_.clients; ++c) {
    clients_.push_back(std::make_unique<Client>(kFirstClientId + c, cluster.schedule(),
                                                cluster.loop(), cluster.network(), observer,
                                                config_.client));
    issue(*clients_.back(), config_.opsPerClient);
  }
}

void Workload::issue(Client& client, int remaining) {
  if (remaining == 0) return;
  std::mt19937_64& rng = cluster_.loop().rng();
  cluster_.loop().after(uniformInt(rng, 0, config_.maxThinkTime), [this, &client, remaining] {
    std::mt19937_64& rng = cluster_.loop().rng();
    std::string key = "k" + std::to_string(uniformInt(rng, 0, config_.keys - 1));
    OpKind kind = OpKind::kGet;
    std::string value;
    if (chance(rng, config_.writeFraction)) {
      kind = chance(rng, 0.5) ? OpKind::kPut : OpKind::kAppend;
      value = "v" + std::to_string(nextValue_++) + ";";
    }
    client.submit(kind, std::move(key), std::move(value), [this, &client, remaining](const auto&) {
      ++completed_;
      issue(client, remaining - 1);
    });
  });
}

}  // namespace orbitkv
