"""Record native training shots with their own pre-action observations."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from bundle import describe, read


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tasks(role):
    fixed = ["post-short","post","post-uphill","post-downhill","strafe","sprint","evade","crossing"]
    if role==1:
        fixed += ["post-deep","distant","approach","retreat","brake"]
    for lane in fixed:
        for presence in ("armed-","armed-wing-",""):
            yield presence+lane
    for lane in (["watch-short","short","evade-short"] if role==3 else
                 ["watch-mid","watch","watch-deep","mid","level","sprint","deep","uphill","downhill","evade"]):
        for weapon in ("armed-",""):
            yield "perch-"+weapon+lane
    # Imposed commands are interventions. Keep their effects visible in
    # the log and separate from the self-directed training examples.
    for lane in (["post","post-short","sprint"] if role==3 else ["post","post-deep","post-short","sprint","crossing"]):
        yield "drift-armed-"+lane


def validate(row, task, seed, role, bank):
    if (row["experiment"]!=task or row["task"]!="marks" or row["seed"]!=seed or seed>>30 or
            row["role"]!=role or row["bank"]!=bank["digest"] or row["initialization_seed"]!=bank["seed"]
            or row["missed"] or row["updates"] or row["teacher"] or not row["continuity"]
            or row["information"]["unbound"]):
        raise ValueError("Training partition, identity, command or memory failure")
    trace = row["bolt_trace" if role==3 else "arrow_trace"]
    score = row["score"]
    if len(trace)!=score["resolved"] or sum(x["hit"] for x in trace)!=score["hits"]:
        raise ValueError("Missing physical shot outcome")
    currents = {x["tick"]:x for x in row["corrections"]}
    if len(currents)!=len(row["corrections"]) or len({x["tick"] for x in trace})!=len(trace):
        raise ValueError("Ambiguous launch or release decision")
    for x in trace:
        if x["tick"] in currents:
            src = currents[x["tick"]]
            if src["focus"]!=x["focus"] or src["target"]!=x["focus"] or len(src["inputs"])!=64:
                raise ValueError("Release was associated with the wrong subject")
    return len(trace),sum(x["tick"] in currents for x in trace)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for key in ("exe","source","evidence"):
        ap.add_argument("--"+key,type=Path,required=True)
    ap.add_argument("--role",type=int,required=True,choices=(1,3))
    ap.add_argument("--seed",type=int,required=True)
    ap.add_argument("--count",type=int,default=48)
    ap.add_argument("--threads",type=int,choices=range(1,5),default=4)
    args=ap.parse_args()
    if not 1<=args.count<=512 or not 0<=args.seed<980000000:
        ap.error("Invalid training seed or number of starts")
    roster=describe(read(args.source))
    bank=next(x for x in roster["banks"] if x["role"]==args.role)
    dest=args.evidence
    dest.mkdir(parents=True,exist_ok=False)
    path=dest/"shots.jsonl.gz"
    env=dict(os.environ)
    env["CURVED_BOLT_AUDIT" if args.role==3 else "CURVED_AIM_AUDIT"]="1"
    plan=[]
    with gzip.open(path,"wt",encoding="utf-8",compresslevel=3) as log, (dest/"stderr.log").open("xb") as err:
        for i,name in enumerate(tasks(args.role)):
            if (dest.parent/"STOP_NEW_JOBS").exists():
                raise InterruptedError("STOP_NEW_JOBS")
            task="marks-"+name+"-calibrate"+("-motionaudit" if name.startswith("drift-") else "")
            seed=args.seed+10000*i
            cmd=[args.exe.resolve(),Path.cwd(),args.source.resolve(),task,str(args.role),str(seed),
                 str(args.count),"0",f"--case-threads={args.threads}"]
            proc=subprocess.run(cmd,env=env,stdout=subprocess.PIPE,stderr=err,check=True,
                                creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
            lines=proc.stdout.splitlines()
            if len(lines)!=args.count:
                raise ValueError("Missing native range starts")
            resolved=covered=0
            for j,line in enumerate(lines):
                row=json.loads(line)
                r,c=validate(row,task,seed+j,args.role,bank)
                resolved+=r
                covered+=c
                log.write(line.decode("utf-8")+"\n")
            plan.append(dict(task=task,seed=seed,n=args.count,resolved=resolved,matched=covered))
            print(name,covered,resolved,flush=True)
    if sha(args.source/f"role-{args.role}.field")!=roster["sha256"][f"role-{args.role}.field"]:
        raise ValueError("Weights changed during collection")
    meta=dict(command=sys.argv,split=0,role=args.role,bank=bank,models=roster,exe=sha(args.exe),
              script=sha(Path(__file__)),plan=plan,sha256=sha(path))
    (dest/"manifest.json").write_text(json.dumps(meta,indent=2)+"\n",encoding="utf-8")


if __name__=="__main__":
    main()
