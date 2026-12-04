# OrbitKV Lite

OrbitKV Lite is a small distributed key-value store designed for satellites. Five satellites each keep a
copy of the data and use the Paxos consensus algorithm to keep those copies in sync, so the store still
works when messages get lost or a satellite crashes.

Before saving a write, Paxos normally waits for any 3 of the 5 servers to confirm it, because it has no
idea which ones will be reachable. Satellites are more predictable than that. Their orbits are known in
advance, so you can work out a schedule of which one will be in contact with the ground at any given
time. OrbitKV Lite gives every satellite that schedule and uses it to decide which of them have to
confirm each write.

I compare this with two standard versions of Paxos, both when the schedule is right and when it's wrong.
Using the schedule cuts the Accept messages (the ones that ask a satellite to store a write) from 4
per write to 1. Everything is written in C++20 and runs in a simulator, with the five satellites arranged
in a ring.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DORBITKV_SANITIZE=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --parallel 4
```

## Design

Time is cut into windows and each window belongs to one satellite (or node), the owner. Clients send
their requests to the owner, which runs both phases of Paxos for every write. In the prepare phase it
asks the other nodes whether they have already accepted something for this log slot. If one of them has,
the owner must finish that write before trying its own. In the accept phase it asks nodes to store the
write.

The set of nodes that has to answer in a phase is called a quorum. With owner `s` (add and subtract mod
5), the three versions use these:

| | Prepare | Accept |
|---|---|---|
| Majority | any 3 | any 3 |
| Static Flexible Paxos | any 4 | any 2 |
| Scheduled | `s`, `s-1`, `s+2` | `s`, `s+1` |

Paxos only works if a new owner's prepare quorum overlaps every accept quorum used before it. Otherwise
an old write could be committed without the new owner finding out. The scheduled accept quorums are pairs
of neighbours, and a ring of five only has five of those: 01, 12, 23, 34 and 40. When node 0 is the owner
it prepares with 0, 4 and 2, and you can check that each pair contains at least one of them. Rotating the
ring gives the same result for the other owners. (During the first five windows some pairs haven't been
used yet, so the prepare quorum can be smaller.) Nodes run this check in code on startup and refuse to
start with quorums that don't overlap.

If a node in the quorum is down, the owner has to wait for it. Taking any three prepare replies instead
would be faster but it can lose data. Suppose nodes 0 and 1 commit X and then get cut off from the rest.
Node 2 becomes the owner, hears back from 2, 3 and 4, and none of them know about X, so it commits Y in
the same slot. There's a test that plays this out, first with the shortcut and then with the real quorums:

```sh
ctest --test-dir build -R FallbackDemo -V
```

## Results

The schedule won't always be right, so the experiments break it on purpose. Clocks run fast or slow,
owners start late, and links go down without warning. The error rate on the x-axis is the chance of each
of those happening.

![Messages per write](results/messages.png)

The Accept savings hold up at every error rate. Prepare messages climb because owners have to retry when a
node they need doesn't answer, and at 50% errors that uses up most of what was saved.

![Write latency against schedule error rate](results/latency.png)

On short links with no errors, a scheduled write averages 84 ms and a majority write 79 ms. The gap grows
with longer links, since the scheduled prepare phase has to reach a node two hops away while a majority
only needs the two next door. Most of that could be avoided by preparing once per window, the way
Multi-Paxos does, but that isn't implemented yet.

![Time spent waiting for unreachable quorum members](results/waiting.png)

Errors also hurt scheduled quorums more because no other node can fill in for a missing one. At a 50%
error rate a write spends about 40 ms on average waiting for nodes that don't reply.

![Share of runs that decided two ops for one slot](results/divergence.png)

This last plot counts runs where two different writes were committed to the same slot. "Unsafe fallback"
is the shortcut described above, and it failed in 4 to 13% of runs once there were any errors. The
scheduled quorums had zero failures in 1,800 runs.

`scripts/reproduce.sh` reruns everything and redraws the plots (it needs Python 3). The settings for each
experiment are in `bench/configs`, and the raw averages are in `results/summary.csv`.

## Limitations

All of this runs in a simulator with fixed delays and randomly generated failures, not real orbital data.
The number of nodes is hardcoded to five. Owners handle one write at a time, so the latencies above include
time spent queueing, and the log is never trimmed.
