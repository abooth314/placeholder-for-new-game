"""Bounded, standalone native qualification; never builds or trains policies."""
from __future__ import annotations
import argparse
import ctypes
import datetime as dt
import os
from pathlib import Path
import re
import subprocess
import time
import traceback
try:
    from . import common as io
    from .runner import process_cpu_seconds
except ImportError:
    import common as io
    from runner import process_cpu_seconds

TARGET = "curved_typed_growth_qualification"

def build_lease(path):
    from ctypes import wintypes as w
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    kernel.CreateFileW.restype = w.HANDLE
    kernel.CloseHandle.argtypes = [w.HANDLE]
    handle = kernel.CreateFileW(str(path), 0x80000000, 0, None, 3, 0x80, None)
    if handle == ctypes.c_void_p(-1).value:
        error = ctypes.get_last_error()
        if error in (5, 32, 33): return None
        raise ctypes.WinError(error)
    return kernel, handle

def peak_working_set(process):
    from ctypes import wintypes as w
    class Counters(ctypes.Structure):
        _fields_ = [("cb", w.DWORD), ("faults", w.DWORD)] + [(n, ctypes.c_size_t) for n in
            ("peak", "working", "peak_paged", "paged", "peak_nonpaged", "nonpaged", "pagefile", "peak_pagefile", "private")]
    result = Counters(); result.cb = ctypes.sizeof(result)
    fn = ctypes.WinDLL("psapi", use_last_error=True).GetProcessMemoryInfo
    fn.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD]
    io.require(fn(int(process._handle), ctypes.byref(result), ctypes.sizeof(result)), "Cannot read peak working set")
    return result.peak

def summary_from_log(path, schema):
    import json
    text = io.read_bytes(path).decode("utf-8-sig")
    decoder = json.JSONDecoder()
    for offset, char in enumerate(text):
        if char != "{": continue
        try: value, _ = decoder.raw_decode(text, offset)
        except json.JSONDecodeError: continue
        if isinstance(value, dict) and value.get("schema") == schema: return value
    raise ValueError(f"Missing {schema} in {path}")

class Bootstrap:
    def __init__(self, args):
        self.args = args; self.repo = Path(args.repo).absolute(); self.build = Path(args.build).absolute()
        self.output = Path(args.output).absolute(); self.runtime = Path(args.runtime).absolute()
        self.deadline = dt.datetime.fromisoformat(args.deadline.replace("Z", "+00:00"))
        self.state = {"schema": "typed-growth-qualification-bootstrap-v1", "pid": os.getpid(), "started_utc": io.now(),
                      "state": "waiting-build", "steps": [], "training_launched": False, "learning_pilot_passed": False}
        self.child = None; self.pins = []; self.env = os.environ.copy()

    def update(self):
        self.state["updated_utc"] = io.now(); io.save(self.output / "progress.json", self.state)

    def stopped(self):
        return dt.datetime.now(dt.timezone.utc) >= self.deadline or any(p.exists() for p in
            (self.output / "STOP_NEW_JOBS", self.output.parent / "STOP_NEW_JOBS",
             self.repo / "out/archer-moving-lab-20261121/STOP_NEW_JOBS"))

    def verify(self):
        for pin in self.pins: io.verify(pin)

    def launch(self, name, command):
        io.require(not self.stopped(), "Qualification deadline/STOP reached; successors stopped")
        self.verify()
        log = self.output / (name + ".log")
        io.require(not log.exists(), "Preserve existing qualification log")
        row = {"name": name, "command": command, "state": "waiting-slot"}; self.state["steps"].append(row); self.update()
        queued = time.monotonic()
        with log.open("xb") as stream:
            while True:
                io.require(not self.stopped(), "Stopped while awaiting native slot")
                with io.mutex("Local\\AsterhallowNativeExperimentLaunchV1"):
                    active = io.native_processes()
                    if len(active) < 3 and io.commit_available() >= 4 * io.GIB * (len(active) + 1):
                        self.child = subprocess.Popen(command, cwd=self.repo, env=self.env, stdout=stream, stderr=subprocess.STDOUT)
                        started = time.monotonic()
                        row.update(state="running", pid=self.child.pid, started_utc=io.now(), aggregate_native_before=active,
                                   queued_seconds=started-queued)
                        break
                time.sleep(2)
            # Publication errors after Popen propagate only after the owned child finishes.
            self.update()
            while self.child.poll() is None:
                row.update(wall_seconds=time.monotonic()-started, child_cpu_seconds=process_cpu_seconds(self.child),
                           peak_working_set_bytes=peak_working_set(self.child))
                self.update(); time.sleep(2)
            row.update(exit_code=self.child.returncode, wall_seconds=time.monotonic()-started,
                       child_cpu_seconds=process_cpu_seconds(self.child), peak_working_set_bytes=peak_working_set(self.child))
        row["log"] = io.identity(log); self.verify()
        io.require(row["exit_code"] == 0, f"Qualification failed: {name} exit{row['exit_code']}; preserve {log}")
        row["state"] = "complete"; self.child = None; self.update()
        return row

    def run(self):
        self.output.mkdir(parents=True, exist_ok=True)
        io.require(not (self.output / "progress.json").exists(), "Bootstrap output must be fresh")
        source_paths = set(self.repo.glob("src/**/*.cpp")) | set(self.repo.glob("src/**/*.hpp"))
        for pattern in ("tools/typed*.*", "tests/typed*.*", "cmake/*.cmake"):
            source_paths.update(self.repo.glob(pattern))
        source_paths.update(Path(__file__).parent / name for name in ("qualification_bootstrap.py", "common.py", "runner.py", "protocol.py"))
        source_paths.update(self.repo / p for p in ("CMakeLists.txt", "tools/build.ps1", "tools/build-common.ps1"))
        self.pins = [io.identity(p) for p in sorted(source_paths)]
        self.pins.extend(io.identity(p) for p in sorted((self.runtime / "assets").rglob("*")) if p.is_file())
        io.save(self.output / "source-asset-pins.json", self.pins); self.update()
        lease = None
        try:
            while lease is None:
                io.require(not self.stopped(), "Build wait expired/stopped")
                receipt = self.build / "last-build.json"
                if receipt.exists():
                    value = io.read(receipt)
                    if value.get("started_utc", "") >= self.args.build_started:
                        if self.args.build_log_directory:
                            io.require(Path(value["logs"]).resolve() == Path(self.args.build_log_directory).resolve(),
                                       "Fresh receipt belongs to another build attempt")
                        self.state["observed_build_receipt"] = io.verified_copy(receipt, self.output / "observed-build-receipt.json")
                        self.state["observed_build_metadata"] = value
                        self.state["build_logs"] = [io.verified_copy(path, self.output / ("build-" + path.name))
                                                   for path in Path(value["logs"]).glob("build.*.log")]
                        self.update()
                        io.require(value.get("target") == TARGET and value.get("client") is False and value.get("typed_growth_lab") is True,
                                   "Unexpected fresh build receipt treatment")
                        io.require(value.get("success") is True, "Fresh build failed; no qualification successors")
                        lease = build_lease(self.build / ".curved-build.lock")
                        if lease:
                            io.require(io.read(receipt) == value, "Build receipt changed at lock boundary")
                            self.state["build_receipt"] = io.identity(receipt)
                            self.state["build_metadata"] = value
                if lease is None: self.update(); time.sleep(5)
            self.verify()
            cache = io.read_bytes(self.build / "CMakeCache.txt").decode("utf-8-sig")
            def cached(key):
                found = re.search(r"^"+key+r":[^=]+=(.+)$", cache, re.M); io.require(found, f"Cache missing {key}")
                return Path(found.group(1).strip())
            compiler = cached("CMAKE_CXX_COMPILER"); cmake = cached("CMAKE_COMMAND")
            self.env["PATH"] = str(compiler.parent) + os.pathsep + self.env.get("PATH", "")
            names = ["curved_typed_microarena_tests", "curved_typed_growth_gpu_tests", "curved_typed_growth_legacy_gpu_tests",
                     "curved_typed_growth_readout_features_tests", "curved_typed_growth_lab", "curved_typed_growth_manifest_tests",
                     "curved_typed_growth_contract_tests", "curved_typed_growth_diagnostics_tests", "curved_typed_growth_distribution_tests"]
            executables = {name: self.build / (name + ".exe") for name in names}
            self.pins.extend(io.identity(p) for p in [compiler, cmake, cmake.with_name("ctest.exe"), self.build / "CMakeCache.txt", *executables.values()])
            self.pins.extend(io.identity(p) for p in sorted(compiler.parent.glob("*.dll")))
            self.pins.extend(io.identity(p) for p in sorted(self.build.glob("*.dll")))
            io.save(self.output / "execution-pins.json", self.pins)
            self.state["state"] = "qualifying"; self.update()
            self.launch("cpu-ctest", [str(cmake.with_name("ctest.exe")), "--test-dir", str(self.build), "-j1", "--output-on-failure",
                "--output-junit", str(self.output / "cpu-junit.xml"), "-R", "^typed_growth_(manifest|contract|diagnostics|distribution)$"])
            import xml.etree.ElementTree as xml
            junit = xml.fromstring(io.read_bytes(self.output / "cpu-junit.xml"))
            tests = list(junit.iter("testcase"))
            io.require(len(tests) == 4 and not list(junit.iter("failure")) and not list(junit.iter("skipped")),
                       "CPU CTest must execute all four named contracts without failure/skip")
            self.state["cpu_junit"] = io.identity(self.output / "cpu-junit.xml")
            codec = self.output.parent / ("codec-first-" + self.output.name)
            self.launch("codec", [str(executables["curved_typed_microarena_tests"]), str(self.repo), "--codec-only", "true", "--codec-directory", str(codec)])
            io.require(io.read(codec / "codec-results.json")["passed"] is True, "Codec receipt failed")
            self.state["codec_receipt"] = io.identity(codec / "codec-results.json")
            for label, executable, arguments in (("growth-gpu", "curved_typed_growth_gpu_tests", ["--suite", "all"]),
                    ("legacy-gpu", "curved_typed_growth_legacy_gpu_tests", []), ("readout-features", "curved_typed_growth_readout_features_tests", [])):
                self.launch(label, [str(executables[executable]), *arguments])
            for scenario in ("mount-near", "focus-support"):
                row = self.launch("fixture-" + scenario, [str(executables["curved_typed_microarena_tests"]), str(self.runtime), "--scenario", scenario,
                    "--role", "1", "--seed", "370031", "--split", "train", "--layout", "0", "--seconds", "24"])
                result = summary_from_log(row["log"]["path"], "typed-microarena-qualification-v1")
                io.require(result["passed"] is True and len(result["episodes"]) == 1, "Fresh teacher fixture failed")
                metrics = result["episodes"][0]
                io.require(metrics["role_index"] == 1 and metrics["scenario"] == scenario and metrics["teacher_actions_executed"] is True and
                    metrics["accepted_training_updates"] == 0 and metrics["recurrent_continuity_max_error"] == 0, "Fixture physical/continuity contract failed")
                row["exact_metrics"] = metrics; io.save(self.output / ("fixture-" + scenario + ".json"), result); self.update()
            self.verify(); self.state.update(state="complete", passed=True, finished_utc=io.now(),
                limits=["Numeric/ABI/native-teacher qualification only", "No learning-pilot pass; no trained-policy competence claim"])
            self.update(); io.immutable_json(self.output / "qualification-results.json", self.state)
        except BaseException as error:
            self.state.update(state="failed", passed=False, error=repr(error), traceback=traceback.format_exc(), finished_utc=io.now())
            # No successor launches; preserve and drain an owned child before releasing the build lease.
            self.state["boundary_stop"] = io.boundary_stop(self.output, self.repo / "out", repr(error))
            if self.child is not None and self.child.poll() is None: self.child.wait()
            try: self.update()
            except BaseException: pass
            raise
        finally:
            if lease: lease[0].CloseHandle(lease[1])

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("repo", "build", "output", "runtime", "build-started", "deadline"): parser.add_argument("--"+key, required=True)
    parser.add_argument("--build-log-directory", help="Exact immutable log directory of the authorized build attempt")
    Bootstrap(parser.parse_args()).run()

if __name__ == "__main__": main()
