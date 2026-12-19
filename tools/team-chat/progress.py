"""Report offline training progress to the terminal and a live status file."""

from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sys
import time


def duration(seconds):
    if seconds is None:
        return "estimating"
    minutes, seconds = divmod(round(seconds), 60)
    hours, minutes = divmod(minutes, 60)
    return f"{hours:d}:{minutes:02d}:{seconds:02d}"


def write_status(path, text):
    partial = path.with_suffix(".tmp")
    for attempt in range(8):
        try:
            partial.write_text(text, encoding="utf-8")
            partial.replace(path)
            return
        except PermissionError:
            if attempt == 7:
                print(f"Could not refresh {path}", file=sys.stderr)
            else:
                time.sleep(0.02)


class TrainingProgress:
    def __init__(self, out, epochs, device, interval, total_examples=None, first_epoch=1):
        self.path = Path(out) / "progress.json"
        self.started = time.monotonic()
        self.phase_started = self.started
        self.last = float("-inf")
        self.last_print = float("-inf")
        self.last_sample_time = None
        self.last_sample_count = 0
        self.rate = None
        self.interval = interval
        self.record = {"state": "running", "pid": os.getpid(), "device": device, "epochs": epochs,
                       "epoch": first_epoch - 1,
                       "total_examples": total_examples, "examples_processed": 0, "pairs_processed": 0}

    def elapsed(self):
        return time.monotonic() - self.started

    def phase(self, label, **details):
        self.phase_started = time.monotonic()
        self.last_sample_time = self.phase_started
        self.last_sample_count = 0
        self.rate = None
        self.record.update(phase=label, phase_completed=0, phase_total=None, phase_unit=None,
                           rate_per_second=None, eta_seconds=None)
        self.record.update(details)
        self.publish(force=True)

    def tick(self, completed, **details):
        self.record.update(phase_completed=completed, **details)
        now = time.monotonic()
        if now - self.last >= self.interval:
            self.publish(now=now)

    def finish(self, state, **details):
        self.record.update(state=state, phase=state.capitalize(), eta_seconds=None, rate_per_second=None,
                           phase_completed=0, phase_total=None, phase_unit=None)
        self.record.update(details)
        self.publish(force=True)

    def publish(self, force=False, now=None):
        now = time.monotonic() if now is None else now
        done, total = self.record["phase_completed"], self.record["phase_total"]
        elapsed = now - self.phase_started
        if self.record["state"] == "running" and done > self.last_sample_count and now - self.last_sample_time >= 1:
            sample = (done - self.last_sample_count) / (now - self.last_sample_time)
            self.rate = sample if self.rate is None else 0.25 * sample + 0.75 * self.rate
            self.last_sample_count, self.last_sample_time = done, now
        rate = self.rate if self.record["state"] == "running" else None
        eta = max(total - done, 0) / rate if total and rate else None
        self.record.update(elapsed_seconds=round(now - self.started, 1), phase_elapsed_seconds=round(elapsed, 1),
                           rate_per_second=round(rate, 2) if rate else None,
                           eta_seconds=round(eta) if eta is not None else None,
                           updated_at=datetime.now(timezone.utc).isoformat())
        write_status(self.path, json.dumps(self.record, indent=2) + "\n")
        self.last = now
        if force or now - self.last_print >= 30:
            line = self.record["phase"]
            if total:
                fraction = min(done / total, 1.0)
                filled = int(fraction * 20)
                bar = "#" * filled + "-" * (20 - filled)
                line += f" [{bar}] {100 * fraction:5.1f}%  {done:,}/{total:,} {self.record['phase_unit']}"
            if rate:
                line += f"  {rate:,.1f}/s  ETA {duration(eta)}"
            if self.record.get("loss") is not None and self.record["phase_unit"] == "examples":
                line += f"  loss {self.record['loss']:.4f}"
            line += f"  elapsed {duration(self.record['elapsed_seconds'])}"
            print(line, flush=True)
            self.last_print = now
