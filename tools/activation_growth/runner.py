"""Resumable three-slot native job runner with immutable committed receipts."""
from __future__ import annotations
import concurrent.futures
import copy
import ctypes
import datetime as dt
import json
import os
from pathlib import Path
import shutil
import subprocess
import threading
import time
import traceback
try:
    from . import common as io, protocol
except ImportError:
    import common as io
    import protocol

def process_cpu_seconds(process):
    """Actual child user+kernel CPU time; unrelated to GPU elapsed time."""
    from ctypes import wintypes as w
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetProcessTimes.argtypes = [w.HANDLE, ctypes.POINTER(w.FILETIME), ctypes.POINTER(w.FILETIME), ctypes.POINTER(w.FILETIME), ctypes.POINTER(w.FILETIME)]
    values = [w.FILETIME() for _ in range(4)]
    io.require(kernel.GetProcessTimes(int(process._handle), *(ctypes.byref(value) for value in values)), "Cannot inspect native CPU time")
    return sum((value.dwHighDateTime << 32) | value.dwLowDateTime for value in values[2:]) / 10 ** 7

def receipt_reference(record, root):
    return io.identity(Path(root) / "receipts" / (record["id"] + ".json"))

def load_receipt(reference):
    io.verify(reference)
    record = io.read(reference["path"])
    io.require(record["schema"] == "growth-complete-receipt-v1" and record["state"] == "complete" and
               io.object_hash(record["definition"]) == record["definition_sha256"], "Completed receipt definition changed")
    for pin in record["definition"]["input_pins"] + [record["definition"]["executable"], record["native_result"], record["log"]]: io.verify(pin)
    summary = protocol.validate_result(io.read(record["native_result"]["path"]), record["definition"]["job"])
    for key, value in summary.items(): io.require(record["summary"][key] == value, "Completed native summary changed")
    for key in ("checkpoint_identity", "checkpoint_receipt_identity"):
        if key in record["summary"]: io.verify(record["summary"][key])
    return record

class Runner:
    def __init__(self, config):
        self.config = config
        io.require(config.get("workers", 3) in (1, 2, 3), "Aggregate native worker cap is three")
        self.output = Path(config["output_root"])
        self.control = Path(config["control_root"])
        self.deadline = dt.datetime.fromisoformat(config["deadline_utc"].replace("Z", "+00:00"))
        self.lock = threading.RLock()
        self.abort = threading.Event()
        self.manifest = None
        self.state = None
        self.progress_observer = None

    def stopped(self):
        return dt.datetime.now(dt.timezone.utc) >= self.deadline or any(path.exists() for path in
            (self.output / "STOP_NEW_JOBS", self.control / "STOP_NEW_JOBS"))

    def held(self):
        path = self.control / "HOLD_NEW_JOBS.json"
        return path.exists() and io.read(path).get("held", False)

    def fail_safely(self, row, error, process=None):
        # Abort queues before any potentially failing diagnostic IO.
        self.abort.set()
        with self.lock:
            row.update(state="fault", error=repr(error), failure_is_policy_score=False,
                       traceback=traceback.format_exc())
            row.setdefault("primary_traceback", traceback.format_exc())
        stop = io.boundary_stop(self.output, self.control, repr(error))
        with self.lock: row["boundary_stop"] = stop
        if process is not None and process.poll() is None: process.wait()

    def final_update(self, row, process, primary_error):
        try: self.update()
        except Exception as publication_error:
            self.fail_safely(row, primary_error or publication_error, process)
            if primary_error is None: raise

    def update(self):
        with self.lock:
            state = copy.deepcopy(self.state)
            state.update(updated_utc=io.now(), completed=sum(j["state"] == "complete" for j in state["jobs"]),
                         faults=sum(j["state"] == "fault" for j in state["jobs"]), native_processes=io.native_processes(),
                         available_commit_bytes=io.commit_available(), stop_requested=self.stopped())
            io.save(self.output / (state["batch"] + "-progress.json"), state)
            if self.progress_observer is not None: self.progress_observer(state)

    def commit(self, item, result_path, process=None):
        job, pins = item["job"], item["input_pins"]
        raw = io.read_bytes(result_path)
        report = json.loads(raw.decode("utf-8-sig"))
        summary = protocol.validate_result(report, job)
        for pin in pins: io.verify(pin)
        checkpoint = summary.get("checkpoint")
        if checkpoint:
            bank = Path(checkpoint["weights_path"]).resolve(strict=True)
            io.require(bank.drive.lower() == "c:" and bank.is_relative_to(Path(job["state_directory"]).resolve()), "Checkpoint left registered C state")
            io.require(bank.stat().st_size == checkpoint["bytes"] and io.fnv1a_file(bank) == checkpoint["weights_fnv1a64"] == summary["final_fnv1a64"],
                       "Checkpoint bytes differ from trained bank")
            summary["checkpoint_identity"] = io.identity(bank)
            summary["checkpoint_receipt_identity"] = io.identity(bank.parent / "checkpoint.json")
        record = {"schema": "growth-complete-receipt-v1", "state": "complete", "id": job["id"],
                  "definition": item, "definition_sha256": io.object_hash(item), "summary": summary,
                  "native_result": io.identity(result_path), "result_sha256": __import__("hashlib").sha256(raw).hexdigest(),
                  "log": io.identity(self.output / "logs" / (job["id"] + ".log")), "verified_utc": io.now()}
        if process is not None: record["actual_process_cpu_seconds"] = process_cpu_seconds(process)
        path = self.output / "receipts" / (job["id"] + ".json")
        with self.lock:
            if path.exists():
                prior = io.read(path)
                io.require(prior["definition_sha256"] == record["definition_sha256"] and prior["summary"] == summary and
                           prior["result_sha256"] == record["result_sha256"], "Existing complete receipt differs")
                record = prior
            else: io.save(path, record)
        return record

    def work(self, item):
        job = item["job"]
        output = Path(job["output_directory"])
        result_path = output / "results.json"
        progress_path = output / "progress.json"
        process = None
        primary_error = None
        row = next(row for row in self.state["jobs"] if row["id"] == job["id"])
        try:
            manifest = self.output / "manifests" / (job["id"] + ".json")
            io.immutable_json(manifest, item)
            if result_path.exists():
                record = self.commit(item, result_path)
                with self.lock: row.update(state="complete", receipt=record)
                return record
            io.require(not output.exists(), "Interrupted native output requires review; no overwrite or automatic rerun")
            job_path = self.output / "native-jobs" / (job["id"] + ".json")
            io.immutable_json(job_path, job)
            log_path = self.output / "logs" / (job["id"] + ".log")
            io.require(not log_path.exists(), "Preserve unresolved prior native log")
            io.retry(lambda: log_path.parent.mkdir(parents=True, exist_ok=True))
            while process is None and not self.stopped() and not self.abort.is_set():
                with io.mutex("Local\\AsterhallowNativeExperimentLaunchV1"):
                    live = io.native_processes()
                    minimum = self.config.get("minimum_commit_bytes_per_worker", 4 * io.GIB) * (len(live) + 1)
                    if len(live) < 3 and io.commit_available() >= minimum and not self.held() and not self.stopped() and not self.abort.is_set():
                        for pin in item["input_pins"] + [self.config["executable"]]: io.verify(pin)
                        io.require(shutil.disk_usage(self.output).free > 256 * 1024 ** 2, "Insufficient managed evidence storage")
                        if job["export_checkpoint"]:
                            io.require(shutil.disk_usage(self.config["state_root"]).free > self.config.get("minimum_state_free_bytes", 2 * io.GIB), "Insufficient protected C state space")
                        command = [self.config["executable"]["path"], "--growth-job", str(job_path)]
                        with io.retry(lambda: log_path.open("x", encoding="utf-8")) as stream:
                            process = subprocess.Popen(command, cwd=self.config["runtime_root"], stdout=stream, stderr=subprocess.STDOUT,
                                env=dict(os.environ, SDL_AUDIO_DRIVER="dummy", PATH=str(Path(self.config["executable"]["path"]).parent) + os.pathsep + os.environ.get("PATH", "")))
                        with self.lock: row.update(state="running", pid=process.pid, launched_utc=io.now(), command=command)
                    else:
                        with self.lock: row.update(state="waiting_for_resource_gate", observed_native_processes=live, minimum_commit_bytes=minimum)
                self.update()
                if process is None: time.sleep(2)
            if process is None:
                with self.lock: row["state"] = "not_started"
                return None
            while process.poll() is None:
                if progress_path.exists():
                    try:
                        progress = io.read(progress_path)
                        with self.lock: row["native_progress"] = progress
                    except (OSError, json.JSONDecodeError) as error:
                        # Mutable progress is telemetry; final results remain a
                        # mandatory independently parsed/hash-pinned snapshot.
                        with self.lock: row["telemetry_read_fault"] = repr(error)
                self.update(); time.sleep(2)
            io.require(process.returncode == 0, f"Native fault exit {process.returncode}; preserve {log_path}")
            record = self.commit(item, result_path, process)
            with self.lock: row.update(state="complete", receipt=record)
            return record
        except Exception as error:
            primary_error = error
            self.fail_safely(row, error, process)
            raise
        finally: self.final_update(row, process, primary_error)

    def run(self, batch, definitions):
        io.require(definitions and len({item["job"]["id"] for item in definitions}) == len(definitions), "Nonempty unique job batch required")
        self.state = {"schema": "growth-batch-progress-v1", "batch": batch, "state": "running", "started_utc": io.now(),
                      "jobs": [{"id": item["job"]["id"], "role": item["job"]["role"], "state": "queued"} for item in definitions]}
        while not self.stopped():
            try:
                with io.mutex("Local\\AsterhallowSharedActivationStudyRunnerV1", wait_ms=0):
                    return self._run_owned(definitions)
            except io.LeaseBusy:
                self.state["state"] = "waiting_for_coordinator_lease"
                self.update(); time.sleep(2)
        self.state["state"] = "wrapped"
        self.update()
        return []

    def _run_owned(self, definitions):
        self.state["state"] = "running"
        # Each status snapshot and receipt commit is serialized. Worker state
        # mutations also hold self.lock, so JSON encoders never see live edits.
        self.update()
        with concurrent.futures.ThreadPoolExecutor(max_workers=self.config.get("workers", 3)) as pool:
            futures = [pool.submit(self.work, item) for item in definitions]
            records, errors = [], []
            for future in concurrent.futures.as_completed(futures):
                try:
                    record = future.result()
                    if record: records.append(record)
                except Exception as error: errors.append(error)
        self.state["state"] = "fault" if errors else "complete" if len(records) == len(definitions) else "wrapped"
        try: self.update()
        except Exception as publication_error:
            self.abort.set()
            io.boundary_stop(self.output, self.control, repr(errors[0] if errors else publication_error))
            if not errors: raise
        if errors: raise errors[0]
        return records
