"""Bounded, separate-process runner for the reduced activation laboratory."""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import subprocess
import time


def save(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--mode", choices=["benchmark", "screen"], required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--workers", type=int, choices=[1, 2, 3, 4], default=2)
    parser.add_argument("--updates", type=int, default=32)
    parser.add_argument("--seed", type=int, default=386031)
    parser.add_argument("--eval-seed", type=int, default=784901)
    parser.add_argument("--native-episodes", type=int, choices=range(1,33), default=4)
    parser.add_argument("--class", dest="role", type=int, default=1)
    parser.add_argument("--dataset", type=Path)
    parser.add_argument("--scenario", choices=["foundation","contacts"], default="foundation")
    parser.add_argument("--probes", action="store_true")
    parser.add_argument("--native", action="store_true")
    parser.add_argument("--direct-lstm-output", action="store_true")
    parser.add_argument("--save-weights", action="store_true")
    parser.add_argument("--masks", nargs="+", type=int, choices=range(1,32), default=list(range(1,32)))
    args = parser.parse_args()
    root = args.root.resolve(strict=True)
    base = root / "out/activation-lab-20261120"
    output = args.output.resolve()
    output.relative_to(base)
    output.mkdir(parents=True, exist_ok=False)
    if not 1 <= args.updates <= 256:
        parser.error("updates must be in 1..256")
    env = os.environ.copy()
    env["PATH"] = str(root / ".tools/llvm-mingw-20260616-ucrt-x86_64/bin") + os.pathsep + env["PATH"]
    exe = root / "out/build/curved_typed_activation_lab.exe"
    dataset = (args.dataset or base / "native-teacher.bin").resolve(strict=True)
    command = [str(exe), str(root), "--updates", str(args.updates), "--seed", str(args.seed), "--eval-seed", str(args.eval_seed),
               "--native-episodes", str(args.native_episodes), "--scenario",args.scenario,"--class", str(args.role), "--dataset", str(dataset)]
    if args.direct_lstm_output:
        command += ["--direct-lstm-output"]
    if args.save_weights:
        command += ["--save-weights"]

    def child(mask, folder, extra=()):
        folder.mkdir(parents=True, exist_ok=False)
        log = (folder / "process.log").open("w", encoding="utf-8")
        process = subprocess.Popen(command + ["--mask", str(mask), "--output", str(folder)] + list(extra), cwd=root, env=env, stdout=log, stderr=subprocess.STDOUT)
        return process, log

    if args.mode == "benchmark":
        runs = []
        for count in (1, 2, 4):
            folder = output / str(count)
            folder.mkdir()
            start = folder / "start.json"
            children = []
            try:
                for index in range(count):
                    worker = folder / str(index)
                    ready = folder / f"ready-{index}.json"
                    process, log = child(31, worker, ["--benchmark", "--ready-file", str(ready), "--start-file", str(start)])
                    children.append((process, log, ready, worker))
                deadline = time.monotonic() + 180
                while not all(ready.exists() for _, _, ready, _ in children):
                    if any(process.poll() is not None for process, _, _, _ in children):
                        raise RuntimeError("Benchmark worker exited before barrier; inspect worker logs")
                    if time.monotonic() > deadline:
                        raise RuntimeError("Benchmark readiness timed out")
                    time.sleep(.1)
                began = time.monotonic()
                save(start, {"start": True})
                samples = []
                while any(process.poll() is None for process, _, _, _ in children):
                    if time.monotonic() - began > 600:
                        raise RuntimeError("Benchmark training timed out")
                    sample = subprocess.run(["nvidia-smi", "--query-gpu=memory.used,utilization.gpu", "--format=csv,noheader,nounits"], capture_output=True, text=True, timeout=15)
                    samples.append({"seconds": time.monotonic() - began, "gpu": sample.stdout.strip()})
                    time.sleep(.25)
                seconds = time.monotonic() - began
                for process, log, _, _ in children:
                    log.close()
                    if process.returncode:
                        raise RuntimeError("Benchmark worker failed; inspect worker log")
                results = [json.loads((worker / "results.json").read_text())["results"][0] for _, _, _, worker in children]
                run = {"workers": count, "accepted": sum(item["accepted"] for item in results), "wall_seconds": seconds,
                       "aggregate_updates_per_second": count * args.updates / seconds, "worker_train_seconds": [item["train_seconds"] for item in results],
                       "sum_peak_process_ram_bytes": sum(item["peak_process_ram_bytes"] for item in results),
                       "sum_declared_gpu_buffer_bytes": sum(item["declared_gpu_buffer_bytes"] for item in results), "gpu_samples": samples}
                runs.append(run)
                save(output / "benchmark.json", {"runs": runs, "external_system_load_controlled": False, "barrier_excludes_initialization": True})
                print(f"workers={count} aggregate_updates_per_second={run['aggregate_updates_per_second']:.3f}", flush=True)
            finally:
                for process, log, _, _ in children:
                    if process.poll() is None:
                        process.terminate()
                        process.wait(timeout=30)
                    log.close()
    else:
        extra = []
        if args.probes:
            extra += ["--initial-probes", "--probe-samples", "8"]
        if args.native:
            extra += ["--native"]

        def run(mask):
            folder = output / f"mask-{mask:02}"
            process, log = child(mask, folder, extra)
            try:
                code = process.wait(timeout=900)
                if code:
                    raise RuntimeError(f"Mask {mask} failed; see {folder / 'process.log'}")
                result = json.loads((folder / "results.json").read_text())
                if not result.get("completed"):
                    raise RuntimeError(f"Mask {mask} lacks completion receipt")
                return {"mask": mask, "path": str(folder / "results.json"), "result": result["results"][0]}
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=30)
                log.close()

        done = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as pool:
            masks = sorted(set(args.masks))
            futures = [pool.submit(run, mask) for mask in masks]
            for future in concurrent.futures.as_completed(futures):
                done.append(future.result())
                save(output / "screen.json", {"complete": len(done) == len(masks), "requested_masks": masks, "workers": args.workers, "results": sorted(done, key=lambda item: item["mask"])})
                print(f"completed mask {done[-1]['mask']}; {len(done)}/{len(masks)}", flush=True)


if __name__ == "__main__":
    main()
