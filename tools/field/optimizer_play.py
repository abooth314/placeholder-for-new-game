"""Evaluate a locked optimizer comparison with one native lab process at a time."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time

from receipts import coverage
from layout import ROLES

ARMS=("regular","grokfast")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def verified(path,expected):
    raw=path.read_bytes()
    if sha(raw)!=expected:
        raise ValueError(f"Changed {path}")
    return raw


def summarize(rows):
    s=[r["score"] for r in rows]
    return dict(rounds=len(rows),any_hit=sum(x["projectile_hits"]>0 for x in s),
                dry=sum(not x["attempts"] for x in s),attempts=sum(x["attempts"] for x in s),
                hits=sum(x["projectile_hits"] for x in s),resolved=sum(x["resolved"] for x in s),
                any_damage=sum(r["damage"]>0 for r in rows),
                moving_hits=sum(x["moving_hits"] for x in s),damage=sum(r["damage"] for r in rows),
                target_metres=sum(r["target_metres"] for r in rows),
                pilot_metres=sum(r["pilot_metres"] for r in rows),
                insufficient_motion=sum(r.get("sidestep_qualified") is False for r in rows),
                trained_decisions=sum(r["decisions"] for r in rows))


def run_seed(opt,plan,seed):
    source=opt.models/str(seed)
    train=opt.training/str(seed)
    proof=json.loads((train/"completed.json").read_bytes())
    if proof["seed"]!=seed:
        raise ValueError("Seed mismatch")
    start=verified(source/"initial.field",proof["initial"]["sha256"])
    for a in ARMS:
        if verified(source/f"{a}-0.field",proof["files"][f"{a}-0"]["sha256"])!=start:
            raise ValueError("The two arms have different starting weights")
    # This private scratch roster belongs solely to this invocation. No
    # playtest or trainer file is written. Every payload is verified first.
    stage=opt.stage/str(seed)
    stage.mkdir()
    for role in ROLES:
        if role!=1:
            bank=f"role-{role}.field"
            with (stage/bank).open("xb") as f:
                f.write(verified(source/bank,proof["fillers"][str(role)]["sha256"]))
    active=stage/"role-1.field"
    previous=None
    def simulate(task,base,n,extra=()):
        if (opt.training.parent/"STOP_NEW_JOBS").exists():
            raise InterruptedError("STOP_NEW_JOBS")
        cmd=[opt.exe.resolve(),Path.cwd(),stage.resolve(),task,"1",str(base),str(n),str(plan["split"]),*extra]
        proc=subprocess.run(cmd,capture_output=True,creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        rows=[json.loads(l) for l in proc.stdout.splitlines()]
        if proc.returncode and not (task=="verify" and proc.returncode==1 and len(rows)==1 and
                                    b"parity failed" in proc.stderr):
            raise RuntimeError(f"{task} failed {proc.returncode}: {proc.stderr[-1024:]!r}")
        if len(rows)!=n or any(r["bank"]!=digest or r["initialization_seed"]!=seed or
                               r["role"]!=1 or r["experiment"]!=task for r in rows):
            raise RuntimeError("Missing episode or wrong frozen model")
        return rows,proc.returncode==0
    poses={}
    filename=opt.evidence/f"{seed}.jsonl.gz"
    result={"seed":seed,"initial":sha(start),"checks":{}}
    t0=time.perf_counter()
    with gzip.open(filename,"xt",encoding="utf-8",compresslevel=2) as out:
        for percent in plan["fractions"]:
            order=ARMS if (percent+seed)%2 else ARMS[::-1]
            for arm in order:
                tag=f"{arm}-{percent}"
                meta=proof["files"][tag]
                data=verified(source/(tag+".field"),meta["sha256"])
                if previous is not None:verified(active,previous)
                with active.open("xb" if previous is None else "wb") as f:f.write(data)
                previous=meta["sha256"]
                digest=str(int.from_bytes(verified(active,previous)[24:32],"little"))
                verified(train/tag/"reference-1.json",meta["reference"])
                rows,qualified=simulate("verify",1,1,[train/tag])
                current={"bank":digest,"sha256":previous,"verified":qualified,"parity":rows[0],"lanes":{}}
                for index,lane in enumerate(plan["lanes"]):
                    task=lane+"-motionaudit" if lane.startswith("marks-drift-") else lane
                    count=plan["starts"]
                    base=plan["base_seed"]+index*100000
                    rows,_=simulate(task,base,count,["--case-threads=4"] if task.startswith("marks-") else [])
                    for row in rows:
                        if (row["updates"] or row["teacher"] or row["missed"] or not row["continuity"] or
                                row["information"]["unbound"] or row["decisions"]<1):
                            raise RuntimeError(f"Invalid live decisions {seed} {tag} {task}")
                    pose=coverage(task,rows,[1],base,count,plan["split"])
                    if not pose or poses.setdefault(task,pose)!=pose:
                        raise RuntimeError(f"Mismatch in initial actors {seed} {tag} {task}")
                    current["lanes"][lane]=summarize(rows)
                    for row in rows:
                        out.write(json.dumps([tag,row],separators=(",",":"),allow_nan=False)+"\n")
                result["checks"][tag]=current
                print(seed,tag,"verified",qualified,"hits",sum(v["hits"] for v in current["lanes"].values()),
                      "elapsed",round(time.perf_counter()-t0,1),flush=True)
            if percent==0 and result["checks"]["regular-0"]!=result["checks"]["grokfast-0"]:
                raise RuntimeError("Zero-update physical controls differ")
    result.update(poses=poses,raw=sha(filename.read_bytes()),seconds=time.perf_counter()-t0)
    with (opt.evidence/f"{seed}.json").open("x") as f:
        json.dump(result,f,indent=1,allow_nan=False)
    return poses


def main():
    parser=argparse.ArgumentParser()
    for k in ("protocol","training","models","exe","stage","evidence"):
        parser.add_argument("--"+k,type=Path,required=True)
    parser.add_argument("--seeds",nargs="+",type=int)
    parser.add_argument("--wait-seconds",default=0,type=int)
    opt=parser.parse_args()
    plan=json.loads(opt.protocol.read_bytes())
    training=json.loads((opt.training/"plan.json").read_bytes())
    verified(opt.exe,plan["exe"])
    if (plan["fractions"]!=training["fractions"] or plan["arms"]!=list(ARMS) or
            training["arms"]!=plan["arms"] or plan["seeds"]!=training["seeds"] or
            not 1<=plan["starts"]<=500 or plan["split"]!=1 or len(set(plan["lanes"]))!=len(plan["lanes"])):
        raise ValueError("Mismatched protocol")
    opt.stage.mkdir(parents=True)
    opt.evidence.mkdir(parents=True)
    first=None
    for seed in opt.seeds or plan["seeds"]:
        if seed not in plan["seeds"]:
            raise ValueError("Seed outside registered comparison")
        start=time.monotonic()
        while not (opt.training/str(seed)/"completed.json").exists():
            if time.monotonic()-start>opt.wait_seconds or (opt.training.parent/"STOP_NEW_JOBS").exists():
                raise TimeoutError(f"Training is incomplete for {seed}")
            time.sleep(5)
        poses=run_seed(opt,plan,seed)
        if first is not None and first!=poses:
            raise RuntimeError("Game starts changed across initializations")
        first=poses
    with (opt.evidence/"complete.json").open("x") as f:
        json.dump({"seeds":opt.seeds or plan["seeds"],"protocol":sha(opt.protocol.read_bytes()),
                   "runner":sha(Path(__file__).read_bytes())},f)


if __name__=="__main__":
    main()
