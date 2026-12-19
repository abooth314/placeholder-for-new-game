"""Recheck a paired optimizer run and publish a standalone interactive workbook."""
from collections import defaultdict
import argparse
import csv
import gzip
import itertools
import json
import math
from pathlib import Path
import random
import statistics

from optimizer_play import ARMS, sha, summarize, verified
from receipts import coverage


def expect(ok, reason):
    if not ok:
        raise ValueError(reason)


def paired(deltas):
    """Pair by initialization. Never treat arrows as independent model fits."""
    n=len(deltas)
    if not n or not all(map(math.isfinite,deltas)):
        raise ValueError("Missing or invalid matched differences")
    mean=statistics.fmean(deltas)
    summary=dict(n=n,mean=mean,median=statistics.median(deltas),
                 ahead=sum(x>0 for x in deltas),behind=sum(x<0 for x in deltas))
    if n>1:
        r=random.Random(586173)
        samples=sorted(statistics.fmean(r.choices(deltas,k=n)) for _ in range(20000))
        summary["bootstrap95"]=[samples[499],samples[19499]]
        if n<=16:
            observed=abs(sum(deltas))-1.e-10
            tail=sum(abs(sum(t))>=observed for t in itertools.product(*[(x,-x) for x in deltas]))
            summary["two_sided_sign_flip"]=tail/(2**n)
    return summary


def aggregate(lanes):
    return {k:sum(v[k] for v in lanes.values()) for k in next(iter(lanes.values()))}


def area(x,y):
    if x[0]!=0 or x[-1]!=100 or sorted(set(x))!=x or len(x)!=len(y):
        raise ValueError("Unexpected learning schedule")
    return sum((b-a)*(u+v)/200 for a,b,u,v in zip(x,x[1:],y,y[1:]))


def checked_native(opt,plan,seed,world,proof):
    groups=defaultdict(list)
    path=opt.worlds/f"{seed}.jsonl.gz"
    verified(path,world["raw"])
    with gzip.open(path,"rt",encoding="utf-8") as raw:
        for line in raw:
            tag,row=json.loads(line)
            expect(row["role"]==1 and row["initialization_seed"]==seed and not row["updates"] and
                   not row["teacher"] and not row["missed"] and row["continuity"] and row["decisions"]>0
                   and not row["information"]["unbound"],"Unqualified native decisions")
            groups[tag,row["experiment"]].append(row)
    tags={f"{arm}-{p}" for arm in ARMS for p in plan["fractions"]}
    expect(set(world["checks"])==set(proof["files"])==tags,"Incomplete checkpoint grid")
    expect(world["checks"]["regular-0"]==world["checks"]["grokfast-0"],"Different zero-update controls")
    for tag in tags:
        item=world["checks"][tag]
        model=proof["files"][tag]
        raw=verified(opt.models/str(seed)/(tag+".field"),model["sha256"])
        verified(opt.training/str(seed)/tag/"reference-1.json",model["reference"])
        expect(item["sha256"]==model["sha256"] and item["bank"]==str(int.from_bytes(raw[24:32],"little")),
               "Mismatched checkpoint bytes")
        expect(not tag.endswith("-0") or item["sha256"]==proof["initial"]["sha256"],"Unmatched initialization")
        parity=item["parity"]
        expect(parity["bank"]==item["bank"] and parity["initialization_seed"]==seed and
               parity["button_sign_rank_sign_or_argmax_checks"]>0,"Mismatched forward test")
        qualified=(not parity["decision_changes"] and parity["max_scaled_error"]<.000035
                   and parity["max_abs"]["history"]<.000035 and max(parity["max_abs"].values())<.00035)
        expect(qualified==item["verified"],"Inconsistent native tolerance flag")
        expect(set(item["lanes"])==set(plan["lanes"]),"Unscheduled lane")
        for i,lane in enumerate(plan["lanes"]):
            task=lane+"-motionaudit" if lane.startswith("marks-drift-") else lane
            rows=groups.pop((tag,task))
            expect(all(r["bank"]==item["bank"] for r in rows),"Changed bank in native trial")
            start=coverage(task,rows,[1],plan["base_seed"]+i*100000,plan["starts"],plan["split"])
            expect(start and world["poses"][task]==start and summarize(rows)==item["lanes"][lane],
                   "Replayed summary or start mismatch")
    expect(not groups,"Unexpected native observations")


def read_run(opt,plan,design,seed):
    train=opt.training/str(seed)
    proof=json.loads((train/"completed.json").read_bytes())
    world=json.loads((opt.worlds/f"{seed}.json").read_bytes())
    expect(proof["seed"]==seed==world["seed"] and world["initial"]==proof["initial"]["sha256"],
           "Unexpected initial identity")
    verified(opt.models/str(seed)/"initial.field",world["initial"])
    checked_native(opt,plan,seed,world,proof)
    timing={a:0. for a in ARMS}
    elapsed=0.
    checks=world["checks"]
    for name,steps in design["modules"].items():
        data=json.loads((train/(name+".json")).read_bytes())
        rows=data["checks"]
        expect(data["steps"]==steps and data["batch"]==design["history_batch" if name=="history" else "batch"],
               "Unequal update budget")
        expect(rows["0"]["regular"]==rows["0"]["grokfast"] and
               rows["0"]["regular"]["parameters"]==data["initial"],"Unequal step zero")
        snapshots=[data["heldout"]]+[rows[str(p)].get("batch_sha256") for p in plan["fractions"]]
        expect(snapshots==proof["lesson_digests"][name] and len(set(snapshots))==len(snapshots),
               "Inconsistent or repeated sampled minibatches")
        elapsed+=data["paired_seconds"]
        for arm in ARMS:
            samples=data["update_ms"][arm]
            expect(len(samples)==steps//31 and all(t>0 for t in samples),"Missing timing sample")
            timing[arm]+=statistics.median(samples)*steps/1000
            for p in plan["fractions"]:
                row=rows[str(p)]
                expect(row["step"]==round(steps*p/100),"Unmatched learning fraction")
                r=row[arm]
                item=checks[f"{arm}-{p}"]
                obs=item.setdefault("training",{})
                obs[name+"_loss"]=r["loss"]
                if name=="track":
                    obs["yaw"],obs["pitch"]=r["rate_near_mae"]
                    obs["yaw95"],obs["pitch95"]=r["rate_p95"]
                if name=="fight":
                    for idx,label in ((6,"draw"),(4,"release")):
                        tp=r["tp"][idx]
                        positives=r["synthetic_positives"][idx]
                        expect(positives==tp+r["fn"][idx]>0,"Missing positive label coverage")
                        obs[label+"_recall"]=tp/positives
                        obs[label+"_precision"]=tp/(tp+r["fp"][idx]) if tp+r["fp"][idx] else None
                        obs[label+"_errors"]=r["fn"][idx]+r["fp"][idx]
    for v in checks.values():
        v["total"]=aggregate(v["lanes"])
    return dict(seed=seed,initial=world["initial"],poses=world["poses"],checks=checks,
                update_seconds=timing,paired_seconds=elapsed,play_seconds=world["seconds"],
                measurement_sha256=world["raw"]),proof["lesson_digests"]


def score(record,stamps):
    result={}
    for arm in ARMS:
        items=[record["checks"][f"{arm}-{stamp}"] for stamp in stamps]
        ts=[item["total"] for item in items]
        now=ts[-1]
        per=lambda field:[r[field]/r["rounds"] for r in ts]
        result[arm]=dict(hits=per("hits")[-1],auc=area(stamps,per("hits")),damage=per("damage")[-1],
                         fired=per("attempts")[-1],rounds=per("any_hit")[-1],
                         accuracy=now["hits"]/now["resolved"] if now["resolved"] else None,
                         update_seconds=record["update_seconds"][arm])
    return result


def standalone(path,records):
    """Validate separate complete fits against the original frozen bytes."""
    by_seed={r["seed"]:r for r in records}
    trials=[]
    paired_initial={}
    with path.open(encoding="utf-8-sig") as f:
        for line in f:
            t=json.loads(line)
            tag=t["tag"]
            seed,arm=t["seed"],t["arm"]
            expect(tag.isalnum() and seed in by_seed and arm in ARMS,"Unknown standalone experiment")
            fit=json.loads((path.parent/tag/"fit-1.json").read_bytes())
            actual=by_seed[seed]["checks"][arm+"-100"]["sha256"]
            expect(t["identical"] and t["expected"].lower()==t["actual"].lower()==actual==fit["file"]["sha256"]
                   and ("--grokfast" in fit["command"])==(arm=="grokfast") and fit["seed"]==seed
                   and fit["role"]==1 and fit["initial"]==paired_initial.setdefault(seed,t["initial"])==t["initial"],
                   "Standalone fit identity changed")
            expect(0<t["optimizer_seconds"]<t["seconds"] and math.isfinite(t["seconds"]) and
                   math.isclose(t["optimizer_seconds"],sum(x["seconds"] for x in fit["modules"].values())),
                   "Invalid standalone timing")
            trials.append(dict(seed=seed,arm=arm,seconds=t["seconds"],modules=t["optimizer_seconds"],
                               device=fit["device"],sha256=actual))
    expect(trials and len(trials)==2*len(paired_initial) and
           all([t["arm"] for t in trials if t["seed"]==seed]==list(ARMS)[::1 if i%2==0 else -1]
               for i,seed in enumerate(paired_initial)),"Missing counterbalanced standalone timings")
    return trials


def collect(opt):
    plan=json.loads(opt.protocol.read_bytes())
    design=json.loads((opt.training/"plan.json").read_bytes())
    expect(plan["arms"]==design["arms"]==list(ARMS) and plan["seeds"]==design["seeds"]
           and plan["fractions"]==design["fractions"] and design["role"]==1,"Unexpected paired design")
    expect(plan["split"]==1 and len(set(plan["seeds"]))==len(plan["seeds"]),"Invalid data split or repeated seed")
    if not opt.partial:
        done=json.loads((opt.worlds/"complete.json").read_bytes())
        training=json.loads((opt.training/"complete.json").read_bytes())
        expect(done["seeds"]==plan["seeds"]==training["seeds"] and
               done["protocol"]==sha(opt.protocol.read_bytes()),"Incomplete study")
    runs=[]
    for seed in plan["seeds"]:
        if opt.partial and not (opt.worlds/f"{seed}.json").exists():continue
        run,lessons=read_run(opt,plan,design,seed)
        if runs:
            expect(lessons==first and runs[0]["poses"]==run["poses"],"Different lessons or native starts")
        else:first=lessons
        runs.append(run)
    expect(runs and len({r["initial"] for r in runs})==len(runs),"Missing or repeated initial model")
    scores=[score(r,plan["fractions"]) for r in runs]
    stats={}
    for k in scores[0][ARMS[0]]:
        if all(s[a][k] is not None for s in scores for a in ARMS):
            stats[k]={a:statistics.fmean(s[a][k] for s in scores) for a in ARMS}
            stats[k]["difference"]=paired([s["grokfast"][k]-s["regular"][k] for s in scores])
    strict=[i for i,r in enumerate(runs) if all(r["checks"][a+"-100"]["verified"] for a in ARMS)]
    sensitivity=paired([scores[i]["grokfast"]["hits"]-scores[i]["regular"]["hits"] for i in strict]) if strict else None
    return {"design":{k:v for k,v in design.items() if k not in ("command","sources")},
            "protocol":plan,"partial":opt.partial,"runs":runs,"stats":stats,
            "strict_final":sensitivity,"standalone":standalone(opt.timing,runs) if opt.timing else []}


def write_report(study,dest):
    def rows():
        for run in study["runs"]:
            for tag,item in run["checks"].items():
                a,p=tag.split("-")
                for lane,outcomes in item["lanes"].items():
                    yield dict(seed=run["seed"],arm=a,percent=int(p),lane=lane,
                               verified=item["verified"],decision_changes=item["parity"]["decision_changes"],
                               checkpoint_sha256=item["sha256"],**outcomes,**item["training"])
    with dest.with_suffix(".csv").open("x",newline="",encoding="utf-8") as f:
        table=csv.DictWriter(f,fieldnames=list(next(rows())))
        table.writeheader()
        table.writerows(rows())
    data=json.dumps(study,allow_nan=False,separators=(",",":"))
    with dest.with_suffix(".json").open("x") as f:f.write(data)
    template=Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
    template=template.replace("__STYLE__",Path(__file__).with_name("field_lab.css").read_text(encoding="utf-8"))
    with dest.with_suffix(".html").open("x",encoding="utf-8") as f:
        f.write(template.replace("__STUDY__",data.replace("<","\\u003c")))


def main():
    parser=argparse.ArgumentParser()
    for k in ("training","models","worlds","protocol","output"):
        parser.add_argument("--"+k,type=Path,required=True)
    parser.add_argument("--partial",action="store_true",help="Clearly marked preview of completed pairs only")
    parser.add_argument("--timing",type=Path,help="Standalone counterbalanced initializations and elapsed times")
    parser.add_argument("--duels",type=Path,help="Optional subsequent frozen combat experiment")
    parser.add_argument("--skills",type=Path,help="Reciprocal early/late skill swap on the duel starts")
    opts=parser.parse_args()
    study=collect(opts)
    if opts.skills and not opts.duels:
        parser.error("--skills requires the baseline --duels")
    if opts.duels:
        import optimizer_duels
        duels=optimizer_duels.replay(opts.duels,study)
        if opts.skills:
            study["skills"]=optimizer_duels.replay(opts.skills,study,opts.models,opts.duels)
        study["duels"]=duels
    write_report(study,opts.output)
    print(len(study["runs"]),"pairs",study["stats"]["hits"])


if __name__=="__main__":
    main()
