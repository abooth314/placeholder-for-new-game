"""Finish an active pass, then continue training into numbered GPU checkpoints."""

import argparse
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

from chat import DEFAULT_BASE, HERE, OUTPUT, output_path
from data import require, sha256
from plot_loss import read_status
from progress import write_status


def prevent_idle_sleep():
    set_state = ctypes.WinDLL("kernel32", use_last_error=True).SetThreadExecutionState
    set_state.argtypes = (wintypes.DWORD,)
    set_state.restype = wintypes.DWORD
    continuous = 0x80000000
    if not set_state(continuous | 0x00000001):
        raise ctypes.WinError(ctypes.get_last_error())
    return lambda: set_state(continuous)


def process_alive(pid):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
    kernel.WaitForSingleObject.restype = wintypes.DWORD
    process = kernel.OpenProcess(0x00100000, False, pid)
    if not process:
        return False
    try:
        return kernel.WaitForSingleObject(process, 0) == 0x00000102
    finally:
        kernel.CloseHandle(process)


def wait_for_run(run, evaluation):
    status_path = run / "progress.json"
    while True:
        status = read_status(status_path)
        require(status, f"training status unavailable in {run}")
        if status["state"] == "complete":
            require((run / "last.pt").is_file(), f"{run} completed without last.pt")
            if evaluation:
                # The original run already has an evaluation watcher. Wait for its results before sharing the GPU.
                deadline = time.monotonic() + 90
                while not evaluation.is_file() and time.monotonic() < deadline:
                    time.sleep(2)
            return status
        require(status["state"] == "running", f"original training {status['state']}: {status.get('error', '')}")
        require(process_alive(status["pid"]), "original trainer exited before saving its final weights")
        time.sleep(10)


def verify_inputs(manifest, catalog):
    require(sha256(catalog) == manifest["catalog_sha256"], "catalog changed during the original run")
    for path, expected in manifest["shard_hashes"].items():
        require(sha256(path) == expected, f"training input changed: {path}")


def archive_checkpoint(run, epoch):
    source = run / "last.pt"
    destination = run / f"epoch-{epoch:04}.pt"
    if destination.is_file():
        require(sha256(destination) == sha256(source), f"checkpoint already exists with different weights: {destination}")
        return destination
    temporary = destination.with_suffix(".tmp")
    try:
        shutil.copyfile(source, temporary)
        temporary.rename(destination)
    finally:
        temporary.unlink(missing_ok=True)
    return destination


def training_command(python, out, initial, first, epochs, catalog, manifest):
    settings = manifest["hyperparameters"]
    command = [str(python), "-B", "-u", str(HERE / "chat.py"), "--catalog", str(catalog),
               "train", *manifest["train_shards"], "--out", str(out), "--base", str(DEFAULT_BASE),
               "--init", str(initial), "--device", "cuda", "--epochs", str(epochs), "--keep-every", "1",
               "--first-epoch", str(first), "--seed", str(settings["seed"] + first - 1),
               "--expected-examples", str(manifest["train"]["rows"]), "--max-tokens", str(manifest["max_tokens"])]
    if manifest["holdout_maps"]:
        for map_id in manifest["holdout_maps"]:
            command.extend(("--holdout-map", map_id))
    else:
        command.extend(("--validation", *manifest["validation_shards"]))
    for key in ("batch_size", "negatives", "shuffle_buffer", "teacher_weight", "encoder_lr", "head_lr",
                "weight_decay", "min_logit", "min_margin", "report_margin"):
        if settings[key] is not None:
            command.extend(("--" + key.replace("_", "-"), str(settings[key])))
    if settings["bf16"]:
        command.append("--bf16")
    return command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--epochs", type=int, required=True, help="additional full passes")
    parser.add_argument("--catalog", type=Path, default=HERE / "catalog.json")
    parser.add_argument("--after-report", type=Path, help="allow this existing evaluation to finish at the handoff")
    parser.add_argument("--test", type=Path, help="evaluate the last checkpoint on an additional dataset")
    args = parser.parse_args()
    if os.name != "nt" or args.epochs <= 0:
        parser.error("continuation requires Windows and a positive number of additional epochs")
    run = output_path(args.run)
    out = output_path(args.out)
    log = run / "continuation.log"
    status = run / "continuation.json"
    python = OUTPUT / "setup" / "cuda" / "Scripts" / "python.exe"
    manifest = json.loads((run / "run.json").read_text(encoding="utf-8"))
    require(python.is_file(), "CUDA trainer environment is missing")
    require(not out.exists(), "choose a fresh continuation output directory")

    with log.open("x", encoding="utf-8", buffering=1) as stream:
        def update(state, **details):
            record = {"state": state, "pid": os.getpid(), "out": str(out), "additional_epochs": args.epochs,
                      "updated_unix_seconds": time.time(), **details}
            write_status(status, json.dumps(record, indent=2) + "\n")
            print(json.dumps(record), file=stream, flush=True)

        restore_sleep = None
        try:
            restore_sleep = prevent_idle_sleep()
            update("checking", idle_sleep_inhibited=True)
            verify_inputs(manifest, args.catalog)
            update("waiting", idle_sleep_inhibited=True)
            prior = wait_for_run(run, args.after_report)
            first = prior["epoch"] + 1
            initial = archive_checkpoint(run, prior["epoch"])
            command = training_command(python, out, initial, first, args.epochs, args.catalog, manifest)
            update("training", first_epoch=first, final_epoch=first + args.epochs - 1, checkpoint=str(initial))
            subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, check=True)
            if args.test:
                update("evaluating", final_epoch=first + args.epochs - 1)
                subprocess.run([str(python), "-B", "-u", str(HERE / "chat.py"), "--catalog", str(args.catalog),
                                "evaluate", str(args.test), "--device", "cuda",
                                "--checkpoint", str(out / "last.pt"), "--report", str(out / "timberline-cuda.json"),
                                "--errors", str(out / "timberline-cuda-errors.jsonl")],
                               stdout=stream, stderr=subprocess.STDOUT, check=True)
            update("complete", final_epoch=first + args.epochs - 1)
        except KeyboardInterrupt:
            update("interrupted")
            raise
        except Exception as error:
            update("failed", error=str(error))
            raise
        finally:
            if restore_sleep:
                restore_sleep()


if __name__ == "__main__":
    main()
