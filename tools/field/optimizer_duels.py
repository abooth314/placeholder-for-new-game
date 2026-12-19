"""Exploratory transfer check for a finished paired archer study.

Each duel is a native frozen fight against the installed Lua opponent.
Predeclare checkpoints and placements before the first match. Keep every
seed, including numerical flags in the parent study. One process at a time.
"""
import argparse
from collections import Counter, defaultdict
import gzip
import json
import os
from pathlib import Path
import struct
import subprocess

from layout import ROLES, digest, head_slice
from optimizer_play import ARMS, sha, verified
from optimizer_report import expect, paired
from receipts import coverage


def sides(row):
    # A reversed engagement creates and reports the Lua actor first.
    # Preserve that original order for the separate pose and ID checks.
    pilot,rival=sorted(row["participants"],key=lambda p:p["team"])
    expect(pilot["team"]==0 and rival["team"]==1,"Expected two different sides")
    return pilot,rival


def qualify(row,seed,bank):
    pilot,rival=sides(row)
    expect(row["bank"]==bank and row["initialization_seed"]==seed and row["continuity"] and
           not row["updates"] and not row["missed"] and not row["information"]["unbound"],
           "Invalid native archer")
    expect(pilot["role"]==1 and pilot["team"]==0 and pilot["decisions"] and not pilot["script"] and
           rival["team"]==1 and rival["script"] and rival["script_calls"] and not rival["script_failures"]
           and not rival["decisions"],"Invalid controllers")
    win,loss=row["alive"]==[1,0],row["alive"]==[0,1]
    expect(win==row["passed"] and all(u["ref"]==s["ref"] and u["role"]==s["role"]
           for u,s in zip(row["participants"],row["start"],strict=True)),"Duel identity mismatch")
    return Counter(fights=1,wins=int(win),losses=int(loss),draws=int(not (win or loss)),
                   damage=pilot["damage"],received=rival["damage"],
                   decisions=pilot["decisions"],script_calls=rival["script_calls"],
                   moved=int(pilot["travelled"]>.1),hits=int(pilot["damage"]>0))


def behavior(row):
    return dict(reposition=row["information"]["skill"][9],
                releases=row["accepted"][1][4],primary=row["accepted"][1][6],
                first_hit_ticks=row["first_damage"] if row["damage"][0]>0 else 0)


def evaluate(opt,study,plan,substitute=None):
    starts,results={},[]
    for i,run in enumerate(study["runs"]):
        seed=run["seed"]
        folder=opt.models/str(seed)
        proof=json.loads((opt.training/str(seed)/"completed.json").read_bytes())
        initial=verified(folder/"initial.field",run["initial"])
        expect(proof["seed"]==seed and all(verified(folder/(a+"-0.field"),run["initial"])==initial
               for a in ARMS),"Changed initial model")
        work=opt.stage/str(seed)
        work.mkdir()
        for role in ROLES:
            if role!=1:
                name=f"role-{role}.field"
                with (work/name).open("xb") as f:
                    f.write(verified(folder/name,proof["fillers"][str(role)]["sha256"]))
        dst=work/"role-1.field"
        last=None
        for percent in plan["fractions"]:
            for a in ARMS[::1 if i%2==0 else -1]:
                key=f"{a}-{percent}"
                ref=run["checks"][key]
                model=verified(folder/(key+".field"),ref["sha256"])
                if substitute:
                    model,ref=substitute(folder,run,a,percent,work)
                if last is not None:verified(dst,last)
                with dst.open("wb" if last else "xb") as f:f.write(model)
                last=ref["sha256"]
                bank=str(int.from_bytes(verified(dst,last)[24:32],"little"))
                expect(bank==ref["bank"],"Wrong checkpoint")
                scores={}
                file=opt.evidence/f"{seed}-{key}.jsonl.gz"
                with gzip.open(file,"xt",encoding="utf-8",compresslevel=2) as out:
                    for task,base in plan["tasks"].items():
                        if (opt.evidence.parent/"STOP_NEW_JOBS").exists():
                            raise InterruptedError("STOP_NEW_JOBS")
                        n=plan["count"]
                        cmd=[opt.exe.resolve(),Path.cwd(),work.resolve(),task,"1",str(base),str(n),"1",
                             "--case-threads="+str(opt.threads)]
                        proc=subprocess.run(cmd,capture_output=True,creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
                        if proc.returncode:
                            raise RuntimeError(f"{seed} {key} {task} failed {proc.stderr[-800:]!r}")
                        rows=[json.loads(l) for l in proc.stdout.splitlines()]
                        pose=coverage(task,rows,[1],base,n,1)
                        expect(pose and starts.setdefault(task,pose)==pose,"Different starting bodies")
                        opponents=Counter(sides(row)[1]["role"] for row in rows)
                        expected={r:n//6 for r in ROLES} if task.startswith("cross") else {1:n}
                        expect(opponents==expected,"Different opponent roster")
                        total=Counter()
                        for row in rows:
                            total.update(qualify(row,seed,bank))
                            total.update(behavior(row))
                            out.write(json.dumps(row,separators=(",",":"),allow_nan=False)+"\n")
                        scores[task]=dict(total)
                record=dict(seed=seed,arm=a,percent=percent,checkpoint=last,verified=ref["verified"],
                            scores=scores,filename=file.name,sha256=sha(file.read_bytes()))
                results.append(record)
                print(seed,key,sum(s["wins"] for s in scores.values()),"wins",
                      sum(s["draws"] for s in scores.values()),"draws",flush=True)
    return results,starts


def summarize(records,plan):
    stats={}
    for percent in plan["fractions"]:
        batches=[r for r in records if r["percent"]==percent]
        for label in ("all","cross","duel"):
            outcome=defaultdict(Counter)
            for row in batches:
                for k,s in row["scores"].items():
                    if label=="all" or k.startswith(label):
                        outcome[row["seed"],row["arm"]].update(s)
            rates=[]
            for seed in plan["seeds"]:
                a,b=[outcome[seed,k] for k in ARMS]
                expect(a["fights"]==b["fights"]==plan["count"]*(4 if label=="all" else 2),
                       "Incomplete matched duels")
                rates.append((b["wins"]-a["wins"])/a["fights"])
            cell={"paired_win_rate":paired(rates)}
            for arm in ARMS:
                total=Counter()
                for seed in plan["seeds"]:total.update(outcome[seed,arm])
                cell[arm]=dict(total)
            stats[f"{percent}-{label}"]=cell
    return stats


def hybrid(folder,proof,arm,percent,layer):
    """Reconstruct the intervention bytes directly from both original banks."""
    def source(stamp):
        key=f"{arm}-{stamp}"
        return verified(folder/(key+".field"),proof[key]["sha256"])
    original,donor=source(percent),source(125-percent)
    expect(original[:24]==donor[:24],"Incompatible donor header")
    region=head_slice(layer)
    start,end=32+4*region.start,32+4*region.stop
    payload=original[32:start]+donor[start:end]+original[end:]
    bank=digest(payload)
    return dict(sha256=sha(original[:24]+struct.pack("<Q",bank)+payload),bank=str(bank),verified=None)


def replay(path,study,models=None,control_path=None,*,lesson=None):
    data=json.loads((path/"results.json").read_bytes())
    plan=data["plan"]
    expect(plan==json.loads((path/"plan.json").read_bytes()) and plan["split"]==1 and
           study["protocol"]["seeds"]==plan["seeds"] and plan["fractions"]==[25,100] and
           plan["parent"]==sha(json.dumps(study,allow_nan=False,separators=(",",":")).encode()),
           "Duel study and parent run differ")
    starts={}
    if lesson:
        expect(not control_path and plan==lesson["plan"], "Unmatched lesson intervention")
        starts=dict(lesson["starts"])
    elif control_path:
        ref=verified(control_path/"results.json",plan["reference"])
        control=json.loads(ref)
        expect(plan==dict(control["plan"],reference=sha(ref),swap="skill",donor={"25":100,"100":25}),
               "Unmatched skill intervention")
        starts=dict(control["starts"])
    else:
        expect("swap" not in plan and "lesson" not in plan,"Missing baseline duels")
    runs={r["seed"]:r["checks"] for r in study["runs"]}
    behavioral=defaultdict(Counter)
    cases={(s,a,p) for s in plan["seeds"] for a in ARMS for p in plan["fractions"]}
    for record in data["records"]:
        seed,a,p=record["seed"],record["arm"],record["percent"]
        cases.remove((seed,a,p))
        tag=f"{a}-{p}"
        check=runs[seed][tag]
        if lesson:
            check=lesson["checks"][seed][tag]
        elif control_path:
            check=hybrid(models/str(seed),runs[seed],a,p,plan["swap"])
        expect(record["filename"]==f"{seed}-{tag}.jsonl.gz" and record["checkpoint"]==check["sha256"]
               and record["verified"]==check["verified"],"Altered duel checkpoint")
        raw=verified(path/record["filename"],record["sha256"])
        groups=defaultdict(list)
        for line in gzip.decompress(raw).splitlines():
            row=json.loads(line)
            groups[row["experiment"]].append(row)
        expect(groups.keys()==plan["tasks"].keys()==record["scores"].keys(),"Unexpected duel task")
        for task,base in plan["tasks"].items():
            pose=coverage(task,groups[task],[1],base,plan["count"],1)
            expect(pose and starts.setdefault(task,pose)==pose,"Unmatched duel starts")
            result=Counter()
            for row in groups[task]:
                result.update(qualify(row,seed,check["bank"]))
                behavioral[f"{p}-{a}"].update(behavior(row))
                if "reposition" in record["scores"][task]:
                    result.update(behavior(row))
            expect(dict(result)==record["scores"][task],"Invalid duel outcomes")
    expect(not cases and starts==data["starts"] and summarize(data["records"],plan)==data["stats"],
           "Incomplete or inconsistent duel totals")
    data["behavior"]={k:dict(t) for k,t in behavioral.items()}
    data.pop("pairs",None)
    return data


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for k in ("training","models","report","stage","exe","evidence"):
        parser.add_argument("--"+k,type=Path,required=True)
    parser.add_argument("--count",type=int,default=12)
    parser.add_argument("--threads",type=int,choices=(1,2,3,4),default=4)
    parser.add_argument("--base",type=int,default=28671087)
    opt=parser.parse_args()
    report=opt.report.read_bytes()
    study=json.loads(report)
    expect(not study["partial"] and [r["seed"] for r in study["runs"]]==study["protocol"]["seeds"] and
           6<=opt.count<=96 and opt.count%6==0,"Require a complete parent study and balanced opponents")
    assets=Path("assets/core/bots")
    hashes=lambda:{q.name:sha(q.read_bytes()) for q in sorted(assets.glob("*.lua"))}
    plan=dict(seeds=study["protocol"]["seeds"],parent=sha(report),exe=sha(opt.exe.read_bytes()),
              bots=hashes(),count=opt.count,fractions=[25,100],split=1,threads=opt.threads,
              tasks={t+reverse:opt.base+100000*i for i,t in enumerate(("duel-long","cross-long"))
                     for reverse in ("","-reverse")})
    opt.stage.mkdir()
    opt.evidence.mkdir()
    (opt.evidence/"plan.json").write_text(json.dumps(plan,indent=2))
    rows,starts=evaluate(opt,study,plan)
    expect(plan["bots"]==hashes() and plan["exe"]==sha(opt.exe.read_bytes()),"Duel assets or binary changed")
    results=dict(plan=plan,starts=starts,records=rows,stats=summarize(rows,plan))
    with (opt.evidence/"results.json").open("x",encoding="utf-8") as out:
        json.dump(results,out,indent=2,allow_nan=False)


if __name__=="__main__":
    main()
