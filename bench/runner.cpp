// Runs one experiment and writes a CSV row per client operation.
//
//   orbitkv_bench <config.yaml> <output.csv>
//   orbitkv_bench --check <config.yaml>        parse only
//
// The config is flat YAML: `key: value`, `key: [a, b, c]`, `key: first-last` for seeds, and
// comments. policies, hop_delay_ms, drop_rate and error_rate may be lists; every combination is
// run with every seed. A seed gives all policies the same faults.

#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "check/history.h"
#include "kv/cluster.h"
#include "kv/workload.h"
#include "paxos/quorum.h"
#include "schedule/schedule.h"
#include "sim/faults.h"

namespace orbitkv {
namespace {

std::string trim(const std::string& s) {
  const auto first = s.find_first_not_of(" \t\r");
  if (first == std::string::npos) return "";
  return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

class Config {
 public:
  explicit Config(const std::string& path) : path_(path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open " + path);
    std::string line;
    for (int number = 1; std::getline(file, line); ++number) {
      line = trim(line.substr(0, line.find('#')));
      if (line.empty()) continue;
      const auto colon = line.find(':');
      std::string value = colon == std::string::npos ? "" : trim(line.substr(colon + 1));
      if (value.empty()) fail("line " + std::to_string(number) + " is not 'key: value'");
      if (value.front() == '[' && value.back() == ']') value = value.substr(1, value.size() - 2);
      std::vector<std::string> items;
      std::istringstream in(value);
      for (std::string item; std::getline(in, item, ',');) items.push_back(trim(item));
      const std::string key = trim(line.substr(0, colon));
      if (!values_.emplace(key, items).second) fail("duplicate key " + key);
    }
  }

  std::vector<std::string> strings(const std::string& key) {
    used_.insert(key);
    const auto it = values_.find(key);
    if (it == values_.end() || it->second.empty()) fail("missing key " + key);
    return it->second;
  }

  std::vector<double> numbers(const std::string& key) {
    std::vector<double> result;
    for (const std::string& text : strings(key)) {
      std::size_t used = 0;
      double value = 0;
      try {
        value = std::stod(text, &used);
      } catch (const std::logic_error&) {
      }
      if (used == 0 || used != text.size() || value < 0) fail(key + ": bad number '" + text + "'");
      result.push_back(value);
    }
    return result;
  }

  double number(const std::string& key) {
    const auto all = numbers(key);
    if (all.size() != 1) fail(key + " takes a single value");
    return all[0];
  }
  int integer(const std::string& key) { return static_cast<int>(number(key)); }

  std::pair<std::uint64_t, std::uint64_t> range(const std::string& key) {
    const std::string text = strings(key)[0];
    std::uint64_t first = 0, last = 0;
    char dash = 0;
    std::istringstream in(text);
    if (!(in >> first >> dash >> last) || dash != '-' || !in.eof() || last < first) {
      fail(key + ": expected first-last, got '" + text + "'");
    }
    return {first, last};
  }

  // Catches misspelt keys, which would otherwise be ignored silently.
  void requireAllUsed() const {
    for (const auto& [key, value] : values_) {
      if (!used_.contains(key)) fail("unknown key " + key);
    }
  }

 private:
  [[noreturn]] void fail(const std::string& why) const {
    throw std::runtime_error(path_ + ": " + why);
  }

  std::string path_;
  std::map<std::string, std::vector<std::string>> values_;
  std::set<std::string> used_;
};

std::shared_ptr<const QuorumPolicy> makePolicy(const std::string& name, const Schedule& schedule) {
  if (name == "majority") return std::make_shared<MajorityPolicy>(schedule);
  if (name == "flexible") return std::make_shared<StaticFlexiblePolicy>(schedule);
  if (name == "scheduled") return std::make_shared<ScheduledPolicy>(schedule);
  if (name == "unsafe-fallback") return std::make_shared<UnsafeFallbackPolicy>(schedule);
  throw std::runtime_error("unknown policy " + name);
}

struct Experiment {
  explicit Experiment(Config config)
      : policies(config.strings("policies")),
        hopDelays(config.numbers("hop_delay_ms")),
        dropRates(config.numbers("drop_rate")),
        errorRates(config.numbers("error_rate")),
        seeds(config.range("seeds")),
        schedule(Schedule::ring(config.integer("windows"), config.integer("window_ms"))),
        baseDelay(config.integer("base_delay_ms")),
        faults{.rate = 0,
               .maxSkew = config.integer("max_skew_ms"),
               .maxLateStart = config.integer("max_late_ms"),
               .maxOutage = config.integer("max_outage_ms")},
        workload{.clients = config.integer("clients"),
                 .opsPerClient = config.integer("ops_per_client"),
                 .keys = config.integer("keys"),
                 .writeFraction = config.number("write_fraction"),
                 .maxThinkTime = config.integer("max_think_ms"),
                 .client = {}} {
    config.requireAllUsed();
    for (const std::string& policy : policies) makePolicy(policy, schedule);
  }

  std::vector<std::string> policies;
  std::vector<double> hopDelays, dropRates, errorRates;
  std::pair<std::uint64_t, std::uint64_t> seeds;
  Schedule schedule;
  Time baseDelay;
  RandomFaults faults;
  WorkloadConfig workload;
};

struct RunSpec {
  std::string policy;
  Time hopDelay;
  double dropRate;
  double errorRate;
  std::uint64_t seed;
};

void runOne(const Experiment& experiment, const RunSpec& spec, std::ostream& csv) {
  const Schedule& schedule = experiment.schedule;
  // Two hops is the longest way across the ring.
  const Time roundTrip = 2 * (experiment.baseDelay + 2 * spec.hopDelay);

  std::mt19937_64 faultRng(spec.seed);
  RandomFaults faults = experiment.faults;
  faults.rate = spec.errorRate;

  ClusterConfig config;
  config.seed = spec.seed;
  config.network = {experiment.baseDelay, spec.hopDelay, spec.dropRate};
  config.faults = randomFaultPlan(schedule, faults, faultRng);
  config.replica.proposer.phaseTimeout = roundTrip + 20;
  config.replica.allowUnsafePolicy = spec.policy == "unsafe-fallback";
  Cluster cluster(schedule, makePolicy(spec.policy, schedule), config);

  WorkloadConfig workloadConfig = experiment.workload;
  workloadConfig.client.timeout = 4 * config.replica.proposer.phaseTimeout;
  History history;
  Workload workload(cluster, workloadConfig, history.observer(cluster.loop()));
  while (!workload.finished() && cluster.loop().now() < schedule.end()) {
    cluster.loop().runUntil(cluster.loop().now() + 100);
  }

  const std::size_t divergent = cluster.monitor().divergentSlots().size();
  for (const Operation& o : history.operations()) {
    const ProposalStats stats = cluster.statsFor(o.op.client, o.op.seq);
    csv << spec.policy << ',' << spec.hopDelay << ',' << spec.dropRate << ',' << spec.errorRate
        << ',' << spec.seed << ',' << o.op.client << ',' << o.op.seq << ',' << o.op.kind << ','
        << o.returned.has_value() << ',' << o.returned.value_or(cluster.loop().now()) - o.invoked
        << ',' << stats.prepares << ',' << stats.accepts << ',' << stats.unansweredWait << ','
        << divergent << '\n';
  }
}

int runAll(const Experiment& experiment, const std::string& output) {
  std::ofstream csv(output);
  if (!csv) throw std::runtime_error("cannot write " + output);
  // latency_ms of an op that never completed is the time until the run ended.
  // divergent_slots describes the whole run and repeats on each of its rows.
  csv << "policy,hop_delay_ms,drop_rate,error_rate,seed,client,seq,kind,completed,latency_ms,"
         "prepare_msgs,accept_msgs,unreachable_wait_ms,divergent_slots\n";
  int runs = 0;
  for (const std::string& policy : experiment.policies) {
    for (double hop : experiment.hopDelays) {
      for (double drop : experiment.dropRates) {
        for (double error : experiment.errorRates) {
          for (auto seed = experiment.seeds.first; seed <= experiment.seeds.second; ++seed) {
            runOne(experiment, {policy, static_cast<Time>(hop), drop, error, seed}, csv);
            ++runs;
          }
        }
      }
    }
  }
  csv.flush();
  if (!csv) throw std::runtime_error("failed writing " + output);
  std::cout << runs << " runs -> " << output << '\n';
  return 0;
}

}  // namespace
}  // namespace orbitkv

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  if (args.size() != 2) {
    std::cerr << "usage: orbitkv_bench <config.yaml> <output.csv>\n"
                 "       orbitkv_bench --check <config.yaml>\n";
    return 2;
  }
  try {
    if (args[0] == "--check") {
      const orbitkv::Experiment experiment{orbitkv::Config(args[1])};
      std::cout << args[1] << " is valid\n";
      return 0;
    }
    return orbitkv::runAll(orbitkv::Experiment(orbitkv::Config(args[0])), args[1]);
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
  }
}
