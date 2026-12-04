"""Draws the four figures and results/summary.csv from the CSVs in results/raw."""

import csv
import math
import statistics
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import matplotlib.ticker

RESULTS = Path(__file__).resolve().parent.parent / "results"

# A policy keeps its colour and marker in every figure.
POLICIES = {
    "majority": ("Majority (3/3)", "#257de0", "o"),
    "flexible": ("Static Flexible (4/2)", "#f47230", "s"),
    "scheduled": ("Scheduled", "#00b894", "^"),
    "unsafe-fallback": ("Unsafe fallback", "#f2a600", "D"),
}
INK, MUTED, GRID, AXIS = "#191919", "#666666", "#e7e7e7", "#c2c2c2"
X_LABEL = "Schedule error rate"

plt.rcParams.update({
    "font.size": 10, "text.color": INK, "axes.labelcolor": MUTED, "axes.edgecolor": AXIS,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.grid": True, "axes.axisbelow": True,
    "grid.color": GRID, "grid.linewidth": 0.8, "axes.spines.top": False,
    "axes.spines.right": False, "axes.spines.left": False, "ytick.left": False,
    "axes.titlesize": 10, "axes.titlelocation": "left",
})


def percentile(sorted_values, q):
    return sorted_values[min(len(sorted_values) - 1, int(q * len(sorted_values)))]


def load(experiment):
    """Returns {(hop, policy, error rate): {seed: [write rows]}} and the divergence per run."""
    writes = defaultdict(lambda: defaultdict(list))
    divergent = defaultdict(dict)
    with open(RESULTS / "raw" / f"{experiment}.csv", newline="") as f:
        for row in csv.DictReader(f):
            key = (int(row["hop_delay_ms"]), row["policy"], float(row["error_rate"]))
            divergent[key][row["seed"]] = int(row["divergent_slots"])
            if row["kind"] != "Get":
                writes[key][row["seed"]].append(row)
    return writes, divergent


def mean_and_ci(per_seed):
    """Mean over seeds with a 95% interval. Ops in one run are not independent; seeds are."""
    mean = statistics.fmean(per_seed)
    half = 1.96 * statistics.stdev(per_seed) / math.sqrt(len(per_seed))
    return mean, max(0.0, mean - half), mean + half


def share_and_ci(hits, n):
    """Percentage with a 95% Wilson interval, which stays sensible at zero."""
    z, p = 1.96, hits / n
    centre = (p + z * z / (2 * n)) / (1 + z * z / n)
    half = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / (1 + z * z / n)
    return 100 * p, 100 * max(0.0, centre - half), 100 * (centre + half)


def per_seed_means(writes, column):
    return {key: mean_and_ci([statistics.fmean(int(r[column]) for r in rows)
                              for rows in seeds.values()])
            for key, seeds in writes.items()}


def draw(ax, series, hop):
    """series: {(hop, policy, error rate): (value, low, high)}"""
    for policy, (label, colour, marker) in POLICIES.items():
        points = sorted((rate, *v) for (h, p, rate), v in series.items() if (h, p) == (hop, policy))
        if not points:
            continue
        x, y, low, high = zip(*points)
        ax.fill_between(x, low, high, color=colour, alpha=0.15, linewidth=0)
        ax.plot(x, y, color=colour, marker=marker, markersize=7, linewidth=2, label=label,
                markeredgecolor="white", markeredgewidth=1.2, clip_on=False, zorder=3)
    ax.set_xlabel(X_LABEL)
    ax.xaxis.set_major_formatter(matplotlib.ticker.PercentFormatter(1, decimals=0))
    ax.set_xlim(0, None)
    ax.grid(axis="x", visible=False)


def save(fig, axes, title, subtitle, name):
    for ax in axes:
        ax.set_ylim(0, None)
    height = fig.get_figheight()
    handles, labels = axes[0].get_legend_handles_labels()
    left = 0.6 / fig.get_figwidth()
    fig.text(left, 1 - 0.32 / height, title, fontsize=13, fontweight="bold")
    fig.text(left, 1 - 0.57 / height, subtitle, fontsize=9.5, color=MUTED)
    fig.legend(handles, labels, loc="upper left", bbox_to_anchor=(left - 0.01, 1 - 0.65 / height),
               ncols=len(labels), frameon=False, labelcolor=MUTED, borderaxespad=0)
    fig.subplots_adjust(left=left, right=0.97, bottom=0.55 / height, top=1 - (1.35 if len(axes) > 1 else 1.05) / height,
                        wspace=0.12)
    fig.savefig(RESULTS / name, dpi=160, facecolor="white", metadata={"Software": None})
    plt.close(fig)


def main():
    band = "Mean over seeds, shaded 95% interval"
    writes, _ = load("latency")
    latency = per_seed_means(writes, "latency_ms")
    fig, axes = plt.subplots(1, 2, figsize=(9, 4.4), sharey=True)
    for ax, hop in zip(axes, (5, 20)):
        draw(ax, latency, hop)
        ax.set_title(f"{hop} ms per hop")
    save(fig, axes, "Write latency", f"Milliseconds, including queueing at the owner. {band}",
         "latency.png")

    summary = []
    for (hop, policy, rate), seeds in sorted(writes.items()):
        rows = [r for run in seeds.values() for r in run]
        times = sorted(int(r["latency_ms"]) for r in rows)
        summary.append({
            "policy": policy, "hop_delay_ms": hop, "error_rate": rate, "writes": len(rows),
            "completed_pct": round(100 * statistics.fmean(int(r["completed"]) for r in rows), 2),
            "latency_mean_ms": round(statistics.fmean(times), 1),
            "latency_p50_ms": percentile(times, 0.50), "latency_p95_ms": percentile(times, 0.95),
            "prepare_msgs": round(statistics.fmean(int(r["prepare_msgs"]) for r in rows), 2),
            "accept_msgs": round(statistics.fmean(int(r["accept_msgs"]) for r in rows), 2),
            "unreachable_wait_ms": round(
                statistics.fmean(int(r["unreachable_wait_ms"]) for r in rows), 1),
        })
    with open(RESULTS / "summary.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=summary[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(summary)

    writes, _ = load("messages")
    fig, axes = plt.subplots(1, 2, figsize=(9, 4.4), sharey=True)
    for ax, column, title in zip(axes, ("prepare_msgs", "accept_msgs"), ("Prepare", "Accept")):
        draw(ax, per_seed_means(writes, column), 5)
        ax.set_title(title)
    axes[1].annotate("Majority and Static Flexible coincide", (0, 4), xytext=(0, 10),
                     textcoords="offset points", color=MUTED, fontsize=9)
    save(fig, axes, "Messages per write", f"Requests sent to other nodes. {band}", "messages.png")

    _, divergent = load("divergence")
    shares = {key: share_and_ci(sum(n > 0 for n in runs.values()), len(runs))
              for key, runs in divergent.items()}
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    draw(ax, shares, 5)
    ax.yaxis.set_major_formatter(matplotlib.ticker.PercentFormatter(100, decimals=0))
    ax.yaxis.set_major_locator(matplotlib.ticker.MultipleLocator(5))
    save(fig, [ax], "Runs that decided two ops for one slot",
         "Share of 300 runs per point, shaded 95% interval", "divergence.png")
    with open(RESULTS / "divergence.csv", "w", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(["policy", "error_rate", "runs", "divergent_runs", "divergent_slots"])
        for (_, policy, rate), runs in sorted(divergent.items()):
            writer.writerow([policy, rate, len(runs), sum(n > 0 for n in runs.values()),
                             sum(runs.values())])

    writes, _ = load("waiting")
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    draw(ax, per_seed_means(writes, "unreachable_wait_ms"), 5)
    save(fig, [ax], "Waiting for unreachable quorum members", f"Milliseconds per write. {band}",
         "waiting.png")
    print(f"wrote figures and tables to {RESULTS}")


if __name__ == "__main__":
    main()
