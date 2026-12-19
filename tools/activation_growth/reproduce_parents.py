"""Reproduce the six exact winning frozen jobs with checkpoint export only."""
from __future__ import annotations
import argparse
import concurrent.futures
import copy
import datetime as dt
import os
from pathlib import Path
import shutil
import subprocess
import threading
import time

try: from . import common as io
except ImportError: import common as io

FROZEN_SHA = "83fab352daaaea59f22920c96239c6431bbe7d062fc2d0077a6c568ca6711e0a"
COUNTS = [48, 592, 0, 128, 0]

def prepare(study, state_root):
    refinement = study / "refinement"
    ranking = io.read(refinement / "ranking.json")
    winner = next(row for row in ranking["ranking"] if row["counts"] == COUNTS)
    io.require(set(map(int, winner["roles"])) == set(io.ROLES), "Need all six independent winning banks")
    root = state_root.resolve(strict=True)
    io.require(root.drive.lower() == "c:", "Parent export root must be registered ordinary C")
    jobs = []
    for role in io.ROLES:
        record = winner["roles"][str(role)]
        receipt_path = Path(record["receipt_path"])
        receipt = io.read(receipt_path)
        manifest_path = refinement / "manifests" / (receipt["id"] + ".json")
        manifest = io.read(manifest_path)
        protocol = manifest["protocol"]
        io.require(receipt["state"] == "complete" and receipt["role_index"] == role and protocol["counts"] == COUNTS,
                   "Wrong winning source role/counts")
        io.require(protocol["executable"]["sha256"] == FROZEN_SHA and protocol["seed"] == 836031 and protocol["updates"] == 64,
                   "Parent reproduction requires the frozen original executable/seed/budget")
        io.require(io.object_hash(manifest["command"]) == manifest["command_sha256"] == receipt["command_sha256"] and
                   io.object_hash(protocol) == manifest["protocol_sha256"] == receipt["protocol_sha256"], "Original manifest integrity differs")
        pins = [protocol["executable"], protocol["query_identity"]]
        for pool in protocol["dataset_identities"]: pins += [pool, pool["metadata"]]
        for pin in pins: io.verify(pin)
        source_result = Path(receipt["verified_evidence_copy"])
        io.require(io.digest(source_result) == receipt["result_sha256"], "Winning result evidence changed")
        command = list(manifest["command"])
        runtime = Path(command[1]).resolve(strict=True)
        original_output = Path(manifest["output"]).resolve(strict=True)
        io.require(root.is_relative_to(runtime / "out/activation-lab-20261120"), "Pinned export root escapes frozen runtime guard")
        output = root / f"role-{role}"
        command[command.index("--output") + 1] = str(output)
        io.require("--save-weights" not in command, "Unexpected export in screening source")
        command.append("--save-weights")
        recovered = list(command[:-1]); recovered[recovered.index("--output") + 1] = manifest["command"][manifest["command"].index("--output") + 1]
        io.require(recovered == manifest["command"], "Reproduction changed a scientific command argument")
        jobs.append({"id": f"winning-parent-r{role}", "role_index": role, "command": command,
                     "command_sha256": io.object_hash(command), "source_manifest": io.identity(manifest_path),
                     "source_receipt": io.identity(receipt_path), "source_result": io.identity(source_result),
                     "input_pins": pins, "runtime": str(runtime), "output": str(output),
                     "original_output": str(original_output), "state": "queued"})
    return jobs

def validate(job, evidence):
    expected = io.read(job["source_result"]["path"])
    result_path = Path(job["output"]) / "results.json"
    actual = io.read(result_path)
    io.require(actual.get("completed") is True and len(actual["results"]) == 1, "Reproduction incomplete")
    old, new = expected["results"][0], actual["results"][0]
    for key in ("class", "configuration", "raw_initialized_hash", "initial_hash", "final_hash", "accepted", "rejected",
                "value_head_unchanged", "focus_query_transfer", "native_suites"):
        io.require(new[key] == old[key], f"Reproduction differs in {key}")
    io.require(new["accepted"] == 64 and new["rejected"] == 0 and new["value_head_unchanged"], "Invalid actual update/value counters")
    io.require([suite["scenario"] for suite in new["native_suites"]] == ["foundation", "contacts"], "Missing native cases")
    saved = new["saved_weights"]
    bank = Path(saved["path"]).resolve(strict=True)
    io.require(bank.is_relative_to(Path(job["output"]).resolve()) and bank.drive.lower() == "c:", "Export escaped C state")
    io.require(saved["real_parameters"] == 24753512 and saved["bytes"] == bank.stat().st_size == 24753512 * 4,
               "Exported FP32 layout differs")
    io.require(saved["hash_fnv1a64"] == new["final_hash"], "Export metadata final hash differs")
    actual_fnv = io.fnv1a_file(bank)
    io.require(actual_fnv == new["final_hash"], "Exported bytes do not reproduce the winning final bank")
    normalized = copy.deepcopy(actual)
    normalized["protocol"]["checkpoints_exported"] = expected["protocol"]["checkpoints_exported"]
    normalized["protocol"]["weight_format"] = expected["protocol"]["weight_format"]
    normalized["protocol"]["activation_study"]["weights_retained"] = expected["protocol"]["activation_study"]["weights_retained"]
    io.require(normalized["protocol"] == expected["protocol"], "Protocol changed beyond checkpoint export")
    copied = io.verified_copy(result_path, evidence / (job["id"] + "-results.json"))
    return {"schema": "winning-parent-reproduction-v1", "passed": True, "role_index": job["role_index"],
            "source_manifest": job["source_manifest"], "source_receipt": job["source_receipt"],
            "source_result": job["source_result"], "command": job["command"], "command_sha256": job["command_sha256"],
            "actual_accepted_updates": 64, "native_case_outcomes_exact": True, "raw_init_exact": True,
            "initial_query_bank_exact": True, "final_fnv1a64": actual_fnv, "checkpoint": io.identity(bank),
            "results": copied, "verified_utc": io.now()}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--study", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--state-root", type=Path, required=True)
    parser.add_argument("--deadline", default="2026-11-22T16:08:40Z")
    parser.add_argument("--workers", type=int, choices=(1, 2, 3), default=3)
    parser.add_argument("--execute", action="store_true")
    args = parser.parse_args()
    study, evidence = args.study.absolute(), args.output.absolute() / "parents"
    deadline = dt.datetime.fromisoformat(args.deadline.replace("Z", "+00:00"))
    jobs = prepare(study, args.state_root)
    if not args.execute:
        print(__import__("json").dumps({"mode": "plan_only", "jobs": jobs}, indent=2)); return
    evidence.mkdir(parents=True, exist_ok=True)
    repo = Path(__file__).absolute().parents[2]
    control = repo / "out/archer-moving-lab-20261121"
    def stopped():
        return dt.datetime.now(dt.timezone.utc) >= deadline or any(path.exists() for path in
            (control / "STOP_NEW_JOBS", study / "STOP_NEW_JOBS", args.output / "STOP_NEW_JOBS"))
    def held(): return (control / "HOLD_NEW_JOBS.json").exists() and io.read(control / "HOLD_NEW_JOBS.json").get("held", False)
    lock = threading.RLock(); abort = threading.Event()
    status = {"schema": 1, "state": "running", "started_utc": io.now(), "jobs": jobs, "workers": args.workers}
    def update():
        with lock:
            status.update(updated_utc=io.now(), completed=sum(j["state"] == "complete" for j in jobs),
                          failed=sum(j["state"] == "fault" for j in jobs), native_processes=io.native_processes())
            io.save(evidence / "progress.json", status)
    def work(job):
        receipt_path = evidence / (job["id"] + "-receipt.json")
        try:
            io.immutable_json(evidence / (job["id"] + "-manifest.json"), {key: value for key, value in job.items() if key != "state"})
            if receipt_path.exists():
                old = io.read(receipt_path); io.require(old["passed"] and old["command_sha256"] == job["command_sha256"], "Existing parent identity differs")
                io.verify(old["checkpoint"]); io.verify(old["results"])
                with lock: job.update(state="complete", receipt=old)
                return
            if (Path(job["output"]) / "results.json").exists():
                result = validate(job, evidence)
            else:
                io.require(not Path(job["output"]).exists(), "Preserve interrupted parent export for review")
                process = None
                log_path = evidence / (job["id"] + ".log")
                io.require(not log_path.exists(), "Preserve prior unresolved reproduction log")
                while process is None and not stopped() and not abort.is_set():
                    with io.mutex("Local\\AsterhallowNativeExperimentLaunchV1"):
                        active = io.native_processes()
                        if len(active) < 3 and io.commit_available() >= 4 * io.GIB * (len(active) + 1) and not held() and not stopped():
                            for pin in job["input_pins"] + [job["source_manifest"], job["source_receipt"], job["source_result"]]: io.verify(pin)
                            io.require(shutil.disk_usage(args.state_root).free > io.GIB, "Insufficient C space for parent exports")
                            with io.retry(lambda: log_path.open("x", encoding="utf-8")) as stream:
                                process = subprocess.Popen(job["command"], cwd=job["runtime"], stdout=stream, stderr=subprocess.STDOUT,
                                    env=dict(os.environ, PATH=str(Path(job["runtime"]) / "out/build") + os.pathsep + os.environ.get("PATH", ""), SDL_AUDIO_DRIVER="dummy"))
                            with lock: job.update(state="running", pid=process.pid, launched_utc=io.now())
                    update()
                    if process is None: time.sleep(2)
                if process is None:
                    with lock: job["state"] = "not_started"
                    return
                while process.poll() is None:
                    progress = Path(job["output"]) / "progress.json"
                    if progress.exists():
                        with lock: job["progress"] = io.read(progress)
                    update(); time.sleep(2)
                io.require(process.returncode == 0, f"Native parent exit {process.returncode}: {log_path}")
                with lock: job.update(state="verifying_export", native_exit_code=0)
                update()
                result = validate(job, evidence)
                result["log"] = io.identity(log_path)
            if "log" not in result:
                result["log"] = io.identity(evidence / (job["id"] + ".log"))
            with lock:
                io.immutable_json(receipt_path, result)
                job.update(state="complete", receipt=result)
            print(job["id"], result["final_fnv1a64"], result["checkpoint"]["sha256"], flush=True)
        except Exception as error:
            abort.set()
            with lock: job.update(state="fault", error=repr(error), failure_is_policy_score=False)
            raise
        finally: update()
    with io.mutex("Local\\AsterhallowSharedActivationStudyRunnerV1", wait_ms=0):
        update()
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as pool:
            futures = [pool.submit(work, job) for job in jobs]
            errors = []
            for future in concurrent.futures.as_completed(futures):
                try: future.result()
                except Exception as error: errors.append(repr(error))
        status["state"] = "fault" if errors else "complete" if all(j["state"] == "complete" for j in jobs) else "wrapped"
        update()
        if errors: raise RuntimeError(errors)
        if status["state"] == "complete":
            io.immutable_json(evidence / "qualified-parents.json", {"schema": "qualified-growth-parents-v1", "passed": True,
                "counts": COUNTS, "independent_classes": list(io.ROLES), "classes": {str(j["role_index"]): j["receipt"] for j in jobs}})

if __name__ == "__main__": main()
