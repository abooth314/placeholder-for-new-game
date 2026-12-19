"""Run paired Coppermere or Timberline matches in one native process and audit every result."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time

from bundle import describe, read


def paired(folders, seeds, duration, detail):
    if len(set(seeds)) != len(seeds) or not seeds or not all(0 <= s <= 0xffffffff for s in seeds):
        raise ValueError("Lineups must be distinct uint32 seeds (0 is the stock opening)")
    if not 30 <= duration <= 3600:
        raise ValueError("Expected 30 to 3600 simulated seconds")
    return [dict(models=str(path.resolve()), lineup=seed, seconds=duration, side=side, detail=detail)
            for seed in seeds for path in folders for side in ("blue", "red")]


def check_flights(sides, launches):
    """Audit physical releases separately from damage events and input requests."""
    if type(sides) != list or len(sides) != 2 or type(launches) != int or launches < 0:
        raise ValueError("Expected a two-sided flight log and a nonnegative shot count")
    observed = 0
    for side in sides:
        for key, bands in side.items():
            if not key.endswith(("/arrow", "/magic")) or len(bands) != 6:
                raise ValueError("Unknown projectile family or missing range band")
            for i, b in enumerate(bands):
                if (set(b) != {"launched","resolved","flying","hit","on_focus","known","miss",
                               "shield","expired","moving","moving_hit"} or
                        any(type(v) != int or v < 0 for v in b.values())):
                    raise ValueError("Invalid flight counts")
                if (b["launched"] != b["resolved"] + b["flying"] or
                        sum(b[k] for k in ("hit","miss","shield","expired")) != b["resolved"] or
                        b["known"] != (0 if i == 5 else b["resolved"]) or
                        b["on_focus"] > min(b["hit"], b["known"]) or
                        b["moving"] > b["known"] or b["moving_hit"] > min(b["moving"], b["hit"]) or
                        b["moving"] - b["moving_hit"] > b["resolved"] - b["hit"]):
                    raise ValueError("Contradictory projectile outcomes")
                observed += b["launched"]
    if observed != launches:
        raise ValueError("Projectile count differs from the native match")


def check_row(row, case, roster, prior):
    t = int(case["side"] == "red")
    flags = case.get("mode") == "gulch"
    size, policy = (10,"core:scripted") if flags else (15,"coppermere:scripted")
    tick = row["tick"]
    limit = case["seconds"]*30
    if row["side"] != case["side"] or not row["fast"]:
        raise ValueError("Wrong team or pacing")
    if prior is None:
        if tick or row["lineup_seed"] != case["lineup"] or row["roster"] != roster:
            raise ValueError("Wrong opening or model identity")
        return
    if (prior.get("final") or not prior["tick"] < tick <= limit or
            row["final"] != (row["complete"] or tick == limit)):
        raise ValueError("Unexpected stop or non-monotonic receipt")
    stride = 30*(5 if case["detail"] else 15)
    if tick-prior["tick"] > stride or (not row["final"] and tick % stride):
        raise ValueError("Missing checkpoint")
    f = row["field"]
    if "flights" in row:
        check_flights(row["flights"], row["shots"])
    if (row["errors"] or row["lua_errors"] or f["missed"] or f["updates"] or
            f["information"]["unbound"] or f["roster"] != roster):
        raise ValueError("Bad inference, identity, script or information receipt")
    if (row["learned_samples"][1-t] or row["scripted_samples"][t] or row["policies"][t] or
            any(p != policy for p in row["policies"][1-t])):
        raise ValueError("Controller crossover or wrong opponent")
    if flags and (any(row["native_samples"]) or len(row["recovery"]) != 7 or
                  sum(row["recovery"][1:]) != row["recovery"][0] or
                  any(sc > take for sc,take in zip(row["scores"],row["takes"],strict=True)) or
                  (row["final"] and "flights" not in row)):
        raise ValueError("Gulch controller, flag or flight mismatch")
    if row["final"] and (row["muster"] != [size,size] or min(row["controllers"]) < size or
                         not row["learned_samples"][t] or not row["scripted_samples"][1-t] or
                         not f["inferences"] or row["policies"][1-t] != [policy]):
        raise ValueError("Missing combatants or controller coverage")


def outcome(row, case):
    t = int(case["side"] == "red")
    def pair(k):
        return [row[k][t], row[k][1-t]]
    scores = pair("scores")
    result = "W" if scores[0] > scores[1] else "L" if scores[0] < scores[1] else "D"
    metrics = (dict(takes=pair("takes"),returns=pair("returns"),recovery=row["recovery"])
               if case.get("mode") == "gulch" else dict(captures=pair("captures"),defenses=pair("defenses")))
    return dict(case=row["case"], roster=row["field"]["roster"], lineup=case["lineup"],
                side=case["side"], scores=scores, kills=pair("kills"), damage=pair("damage"),
                **metrics, tick=row["tick"],
                complete=row["complete"], result=result if row["complete"] else "unfinished",
                inferences=row["field"]["inferences"], world_digest=row["world_digest"])


def audit(lines, cases, rosters, progress=False):
    latest = [None]*len(cases)
    results = []
    for line in lines:
        row = json.loads(line)
        i = row["case"]
        if type(i) is not int or not 0 <= i < len(cases):
            raise ValueError("Invalid case index")
        check_row(row,cases[i],rosters[cases[i]["models"]]["roster"],latest[i])
        latest[i] = row
        if row.get("final"):
            results.append(outcome(row,cases[i]))
            if progress:
                print(json.dumps(results[-1]),flush=True)
    if len(results) != len(cases):
        missing={i:r["tick"] if r else None for i,r in enumerate(latest)
                 if not r or not r.get("final")}
        raise ValueError(f"Incomplete batch, last tick by unfinished case {missing}")
    return sorted(results,key=lambda r:r["case"])


def native_receipts(proc, log, dest):
    # Read the exit code before checking completeness. A fault can close
    # stdout without leaving a diagnostic on stderr or a partial JSON row.
    lines=0
    for line in proc.stdout:
        log.write(line)
        log.flush()
        lines+=1
        yield line
    code=proc.wait()
    status=dict(exit_code=code,hex_code=f"0x{code&0xffffffff:08X}",rows=lines)
    (dest/"worker.json").write_text(json.dumps(status,indent=2)+"\n",encoding="utf-8")
    if code:
        raise RuntimeError(f"Native match exited with {status['hex_code']} after {lines} rows. "
                           "See worker.json and stderr.log")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--exe",type=Path,required=True)
    ap.add_argument("--root",type=Path,default=Path.cwd())
    ap.add_argument("--models",type=Path,nargs="+",required=True)
    ap.add_argument("--lineups",type=int,nargs="+",default=[0])
    ap.add_argument("--duration",type=int,default=3600)
    ap.add_argument("--threads",type=int,choices=range(1,9),default=4)
    ap.add_argument("--mode",choices=("coppermere","gulch"),default="coppermere")
    ap.add_argument("--detail",action="store_true")
    ap.add_argument("--collect",action="store_true",help="Include sampled legal planner inputs for training")
    ap.add_argument("--parallel-sight",action="store_true")
    ap.add_argument("--evidence",type=Path,required=True,help="New managed directory")
    args = ap.parse_args()
    cases = paired(args.models,args.lineups,args.duration,args.detail)
    if args.mode == "gulch":
        if args.collect:
            ap.error("Planner training traces are currently available for Coppermere only")
        for case in cases:
            case["mode"]=args.mode
    if args.collect:
        for case in cases:
            case["collect"]=True
    rosters = {str(f.resolve()):describe(read(f)) for f in args.models}
    if len({r["roster"] for r in rosters.values()}) != len(args.models) or len(cases) > 256:
        ap.error("Expected distinct rosters and at most 256 games")
    dest = args.evidence
    dest.mkdir(parents=True,exist_ok=False)
    cmd = [str(args.exe.resolve()),str(args.root.resolve()),"--batch",str(args.threads)]
    env = os.environ.copy()
    if args.parallel_sight:
        env.pop("CURVED_SERIAL_TERRAIN_SIGHT",None)
    else:
        env["CURVED_SERIAL_TERRAIN_SIGHT"] = "1"
    meta = dict(cases=cases,rosters=rosters,command=cmd,parallel_sight=args.parallel_sight,
                executable_sha256=hashlib.sha256(args.exe.read_bytes()).hexdigest())
    (dest/"manifest.json").write_text(json.dumps(meta,indent=2)+"\n",encoding="utf-8")
    start = time.perf_counter()
    with (dest/"matches.jsonl").open("xb") as log, (dest/"stderr.log").open("xb") as errors:
        with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=errors,env=env) as proc:
            try:
                proc.stdin.write(json.dumps(dict(cases=cases)).encode())
                proc.stdin.close()
                results = audit(native_receipts(proc,log,dest), cases, rosters, True)
            except BaseException:
                if proc.poll() is None:
                    proc.terminate()
                raise
    wall = time.perf_counter()-start
    with (dest/"matches.jsonl").open("rb") as receipts:
        raw_sha = hashlib.file_digest(receipts,"sha256").hexdigest()
    summary = dict(wall_seconds=wall,total_simulated_seconds=sum(r["tick"] for r in results)/30,
                   results=results,receipts_sha256=raw_sha)
    (dest/"results.json").write_text(json.dumps(summary,indent=2)+"\n",encoding="utf-8")
    for bank in rosters.values():
        print(bank["roster"],dict(Counter(r["result"] for r in results if r["roster"]==bank["roster"])))


if __name__ == "__main__":
    main()
