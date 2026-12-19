"""Plot training loss and optionally keep sampling a running trainer."""

import argparse
import csv
from datetime import datetime
import json
import math
import os
from pathlib import Path
import time

from chat import output_path


FIELDS = ("elapsed_seconds", "epoch", "examples_processed", "pair_loss", "source")


def load_history(path):
    if not path.exists():
        return []
    with path.open(encoding="utf-8", newline="") as stream:
        return [(float(row["elapsed_seconds"]), int(row["epoch"]), int(row["examples_processed"]),
                 float(row["pair_loss"]), row["source"]) for row in csv.DictReader(stream)]


def read_status(path):
    for _ in range(3):
        try:
            return json.loads(path.read_text(encoding="utf-8"))
        except (FileNotFoundError, PermissionError):
            time.sleep(0.05)
    return None


def record_sample(path, samples, status, offset=0):
    if not status or not status.get("examples_processed") or status.get("loss") is None:
        return False
    boundary = (status.get("epoch_end_elapsed_seconds") is not None or
                status.get("examples_processed") == status.get("total_examples"))
    if status["state"] == "running" and not status["phase"].startswith("Training epoch") and not boundary:
        return False
    seconds = status.get("epoch_end_elapsed_seconds")
    if seconds is None:
        seconds = status["elapsed_seconds"]
    row = (round(offset + seconds, 1), status["epoch"], status["examples_processed"], status["loss"],
           "epoch_end" if boundary else "status")
    if not math.isfinite(row[3]) or row[3] < 0 or samples and row[:3] <= samples[-1][:3]:
        return False
    if samples and row[1:] == samples[-1][1:]:
        return False
    if boundary and any(item[1] == row[1] and item[4] == "epoch_end" for item in samples):
        return False
    with path.open("a", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        if stream.tell() == 0:
            writer.writerow(FIELDS)
        writer.writerow(row)
    samples.append(row)
    return True


def plot(samples, destination):
    import matplotlib

    matplotlib.use("Agg")
    from matplotlib import pyplot as plt
    from matplotlib.ticker import FuncFormatter, MaxNLocator

    figure, axis = plt.subplots(figsize=(9, 4.8), layout="constrained")
    axis.spines[["top", "right"]].set_visible(False)
    axis.grid(axis="y", alpha=0.2)
    axis.set_title("Team chat training loss", loc="left", pad=14, fontweight="bold")
    axis.set_xlabel("Elapsed minutes since run start")
    axis.set_ylabel("Mean training loss within epoch")
    axis.xaxis.set_major_locator(MaxNLocator(nbins=8))
    epochs = sorted({sample[1] for sample in samples})
    for epoch in epochs:
        series = [sample for sample in samples if sample[1] == epoch]
        axis.plot([sample[0] / 60 for sample in series], [sample[3] for sample in series], linewidth=2)
    losses = [sample[3] for sample in samples]
    if min(losses) > 0 and max(losses) / min(losses) >= 5:
        axis.set_yscale("log")
        axis.set_ylabel("Mean training loss within epoch (log scale)")
        axis.yaxis.set_major_formatter(FuncFormatter(lambda value, _: f"{value:g}"))
    ends = [(sample[0] / 60, sample[1]) for sample in samples if sample[4] == "epoch_end"]
    for index, (minutes, epoch) in enumerate(ends):
        axis.axvline(minutes, color="0.55", linestyle="--", linewidth=1, alpha=0.8)
        axis.annotate(f"Epoch {epoch} end", (minutes, 0.98 - 0.07 * (index % 2)), xycoords=("data", "axes fraction"),
                      xytext=(-5, -2), textcoords="offset points", ha="right", va="top", fontsize=9)
    latest = samples[-1]
    axis.scatter(latest[0] / 60, latest[3], color=axis.lines[-1].get_color(), zorder=3)
    axis.annotate(f"{latest[3]:.5g}", (latest[0] / 60, latest[3]), xytext=(-6, 10),
                  textcoords="offset points", ha="right")
    partial = destination.with_suffix(".tmp")
    try:
        figure.savefig(partial, format="png", dpi=144)
        partial.replace(destination)
    finally:
        plt.close(figure)
        partial.unlink(missing_ok=True)


def record_epoch_ends(run, history, samples, status, offset):
    path = run / "curve.jsonl"
    if not path.is_file() or not status:
        return False
    ended = {sample[1] for sample in samples if sample[4] == "epoch_end"}
    receipts = []
    for line in path.read_text(encoding="utf-8").splitlines():
        try:
            receipt = json.loads(line)
        except json.JSONDecodeError:
            continue  # The trainer can be appending the next receipt.
        if "epoch_end_elapsed_seconds" in receipt and receipt["epoch"] not in ended:
            receipts.append(receipt)
    changed = False
    for receipt in receipts:
        row = (round(offset + receipt["epoch_end_elapsed_seconds"], 1), receipt["epoch"],
               status["total_examples"], receipt["train"]["pair_loss"], "epoch_end")
        samples.append(row)
        changed = True
    if changed:
        samples.sort(key=lambda row: row[:3])
        partial = history.with_suffix(".tmp")
        with partial.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(FIELDS)
            writer.writerows(samples)
        partial.replace(history)
    return changed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="directory with progress.json")
    parser.add_argument("--continue-run", type=Path, help="follow a later trainer in the same loss chart")
    parser.add_argument("--follow", action="store_true", help="keep refreshing the plot until training ends")
    parser.add_argument("--seconds", type=float, default=30, help="sampling interval while following")
    args = parser.parse_args()
    if not math.isfinite(args.seconds) or args.seconds < 2:
        parser.error("--seconds must be at least 2")
    run = output_path(args.run)
    history = run / "loss-history.csv"
    continuation = output_path(args.continue_run) if args.continue_run else None
    status_path = run / "progress.json"
    chart = run / "loss.png"
    if not status_path.is_file() and not history.is_file():
        parser.error(f"no training status or loss history in {run}")
    os.environ.setdefault("MPLCONFIGDIR", str(run / "matplotlib-cache"))
    samples = load_history(history)
    needs_plot = True
    original_start = None
    while True:
        original = read_status(status_path)
        if original and original_start is None:
            original_start = datetime.fromisoformat(original["updated_at"]).timestamp() - original["elapsed_seconds"]
        status = original
        active = run
        offset = 0
        if continuation and original and original["state"] == "complete":
            changed = record_sample(history, samples, original)
            status = read_status(continuation / "progress.json")
            if status:
                active = continuation
                offset = (datetime.fromisoformat(status["updated_at"]).timestamp() -
                          status["elapsed_seconds"] - original_start)
        else:
            changed = False
        changed |= record_epoch_ends(active, history, samples, status, offset)
        changed |= record_sample(history, samples, status, offset)
        if samples and (needs_plot or changed):
            plot(samples, chart)
            needs_plot = False
            print(f"{len(samples)} loss samples, latest {samples[-1][3]:.6g} | {chart}", flush=True)
        if not args.follow or status and status["state"] != "running":
            break
        if status and time.time() - (active / "progress.json").stat().st_mtime > 1200:
            parser.exit(1, "Training status has stopped updating\n")
        if status is None and continuation:
            handoff = read_status(run / "continuation.json")
            if handoff and handoff["state"] in ("failed", "interrupted"):
                parser.exit(1, "Training continuation ended before it started\n")
        time.sleep(args.seconds)
    if not samples:
        parser.exit(1, "No training loss samples yet\n")


if __name__ == "__main__":
    main()
