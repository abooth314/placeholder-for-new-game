"""Audit serial against batched native skirmishes, including exact world keys."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path
import time
from types import SimpleNamespace
from layout import OFFSETS
from simulator import Simulator, baseline, sha


def run(opt, threads):
    settings = SimpleNamespace(**vars(opt), workers=1, case_threads=threads)
    settings.evidence = opt.evidence / f"threads-{threads}"
    settings.evidence.mkdir()
    base = baseline(opt.source)
    initial = float(base[0][OFFSETS["escort"]+64])
    changed = [{"role":0, "replace":[[OFFSETS["escort"]+64, -21. if initial>=0 else 21.]]}]
    jobs = [("cross-long",6),("duel-reverse",2),("cross-spar",3),("squad",2),("squad-wall-reverse",2),
            ("squad-spar",1),("contest",2),("contest-trio-reverse",1),("contest-flags",2),
            ("contest-flags-spar-reverse",1)]
    cases = [(task,0,opt.seed+200*i,n*opt.repeats) for i,(task,n) in enumerate(jobs)]
    started = time.perf_counter()
    with Simulator(settings) as sim:
        rows=sim.run(cases,[[],changed,[]])
        if rows[0]!=rows[2] or 2*len(rows[0])!=sim.executed or rows[1][0]["bank"]==rows[0][0]["bank"]:
            raise RuntimeError("Missing or duplicated candidate")
        elapsed=time.perf_counter()-started
        report=dict(threads=threads, cases=sim.executed, seconds=elapsed,
                    cases_per_second=sim.executed/elapsed, starts_sha256=sim.starts)
    payload = settings.evidence / "episodes.jsonl"
    digest = hashlib.sha256()
    with payload.open("x",encoding="utf8") as out:
        for raw in rows[:2]:
            for row in raw:
                out.write(json.dumps(row,separators=(",",":"))+"\n")
                facts={k:v for k,v in row.items() if k!="wall_seconds"}
                digest.update(json.dumps(facts,sort_keys=True,separators=(",",":"),allow_nan=False).encode()+b"\n")
    report.update(raw_sha256=sha(payload), results_sha256=digest.hexdigest())
    print(json.dumps(report),flush=True)
    return report


def validation(opt,threads):
    """Exercise the unpatched, read-only CLI on the selection partition."""
    plan=[("cross-long","all"),("duel-reverse","1"),("defense","0"),("recover","2"),
          ("squad","all"),("squad-wall-reverse","all"),("contest-flags","all"),
          ("contest-trio-reverse","all"),("contest-flags-wall-reverse-noescort","all"),
          ("hold","all"),("reinforce","all"),("split","all"),
          ("marks-cover","1"),("marks-perch-deep","1"),("marks-drift-evade","1"),
          ("marks-march-post-uphill","1")]
    if opt.opponent:
        plan.extend([("contest-spar","all"),("cross-long-reverse-spar","6")])
    folder=opt.evidence / f"validation-threads-{threads}"
    folder.mkdir()
    digest,starts=hashlib.sha256(),hashlib.sha256()
    count=0
    started=time.perf_counter()
    for i,(task,role) in enumerate(plan):
        n=4*opt.repeats
        cmd=[opt.exe.resolve(),Path.cwd(),opt.source.resolve(),task,role,str(opt.seed+100*i),str(n),"1"]
        if "-spar" in task:
            cmd.append(opt.opponent.resolve())
        if threads>1:
            cmd.append(f"--case-threads={threads}")
        path=folder/(task+".jsonl")
        with path.open("xb") as output, (folder/(task+".err")).open("xb") as error:
            subprocess.run(cmd,check=True,stdout=output,stderr=error,
                           creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        rows=[json.loads(line) for line in path.read_bytes().splitlines()]
        if len(rows)!=n*(6 if task=="cross-long" else 1):
            raise RuntimeError(f"Incomplete {task} batch")
        for r in rows:
            bow=task.startswith("marks-")
            if (not bow and r["split"]!=1) or r["experiment"]!=task or r["seed"]>>30!=1:
                raise RuntimeError(f"Wrong exercise or partition in {task}")
            count+=1
            r.pop("seconds" if bow else "wall_seconds")
            starts.update(json.dumps(r["start"],sort_keys=True,allow_nan=False).encode()+b"\n")
            digest.update(json.dumps(r,sort_keys=True,separators=(",",":"),allow_nan=False).encode()+b"\n")
    elapsed=time.perf_counter()-started
    report=dict(threads=threads,cases=count,seconds=elapsed,cases_per_second=count/elapsed,
                starts_sha256=starts.hexdigest(),results_sha256=digest.hexdigest())
    print(json.dumps(report),flush=True)
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("source","exe","evidence"):
        parser.add_argument("--"+name,required=True,type=Path)
    parser.add_argument("--opponent",type=Path)
    parser.add_argument("--validation",action="store_true",help="Compare ordinary read-only checks on selection starts")
    parser.add_argument("--seed",type=int,default=37942919)
    parser.add_argument("--threads",type=int,choices=(2,3,4),default=4)
    parser.add_argument("--repeats",type=int,choices=range(1,9),default=1)
    opt=parser.parse_args()
    if not 0<=opt.seed<999990000:
        parser.error("Expected training seeds")
    opt.evidence.mkdir(parents=True,exist_ok=False)
    measure=validation if opt.validation else run
    serial=measure(opt,1)
    parallel=measure(opt,opt.threads)
    matched=all(serial[k]==parallel[k] for k in ("cases","starts_sha256","results_sha256"))
    result=dict(exe_sha256=sha(opt.exe),serial=serial,parallel=parallel,matched=matched,
                speedup=serial["seconds"]/parallel["seconds"])
    (opt.evidence/"comparison.json").write_text(json.dumps(result,indent=2))
    if not matched:
        raise RuntimeError("Batch changed a receipt, compare episode logs")
    print(f'{serial["cases"]} matching episodes, measured {result["speedup"]:.2f}x throughput')


if __name__=="__main__":
    main()
