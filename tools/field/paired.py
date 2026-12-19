"""Run opposite cues with matching native identities, then replay and guard both histories."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys


def main():
    p = argparse.ArgumentParser()
    p.add_argument("lab", type=Path)
    p.add_argument("root", type=Path)
    p.add_argument("models", type=Path)
    p.add_argument("references", type=Path, help="fresh subdirectory of registered C state")
    p.add_argument("role")
    p.add_argument("seed", type=int)
    p.add_argument("count", type=int)
    p.add_argument("split", type=int, choices=(0, 1, 2))
    p.add_argument("--trace", action="store_true")
    p.add_argument("--ablate", action="store_true")
    args = p.parse_args()
    if args.split and args.ablate:
        p.error("Memory interventions are TRAIN-only")
    if sys.platform == "win32" and args.references.resolve().drive.lower() != "c:":
        p.error("Use registered ordinary C state for references")
    args.references.mkdir(exist_ok=False)
    kinds = ["prefix", "memory"] + (["zero", "swap"] if args.ablate else [])
    for kind in kinds:
        for cue in (1, 2):
            cmd = [args.lab, args.root, args.models, f"{kind}{cue}", args.role, str(args.seed),
                   str(args.count), str(args.split), args.references]
            if args.trace and kind != "prefix":
                cmd.append("trace")
            with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
                count = 0
                for line in proc.stdout:
                    receipt = json.loads(line)
                    count += 1
                    if kind == "prefix":
                        name = receipt["prefix"]
                        for suffix, key in ((".bin","binary"), (".json","metadata")):
                            digest = hashlib.sha256((args.references/(name+suffix)).read_bytes()).hexdigest()
                            if digest != receipt[key]:
                                raise ValueError(f"Bad reference SHA256 {name}")
                        with (args.references/(name+".pins")).open("xb") as f:
                            f.write(line)
                    else:
                        sys.stdout.buffer.write(line)
                        sys.stdout.buffer.flush()
                if proc.wait() or count != args.count * (6 if args.role=="all" else 1):
                    raise RuntimeError(f"Incomplete {kind} cue {cue}")


if __name__ == "__main__":
    main()
