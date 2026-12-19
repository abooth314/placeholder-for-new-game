"""Matched native Field evaluations. Requires only Python 3 and curved_field_lab."""
import argparse
import collections
import concurrent.futures
import hashlib
import json
import os
import subprocess
import statistics
import sys
from pathlib import Path
from receipts import comparisons, coverage

ROLES=(0,1,2,3,5,6)
PARTITIONS=("train","selection","test")
SKIRMISHES=("duel","cross","squad","contest","split","hold","reinforce","defense","recover","marks")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def schedule(opt):
    n=opt.count
    # The same starts are used for every intervention on the same task.
    def group(label):
        return label in opt.groups or "all" in opt.groups
    if group("aim"):
        for i,task in enumerate(("foundation","tracking","distractors","contacts","contacts-broad")):
            yield task, "1", i, n
        for tag in ("-noaim","-passive","-wide","-nosense"):
            yield "contacts-broad"+tag, "1", 4, n
    if group("drill"):
        for i,task in enumerate(("mixed","live")):
            yield task, "all", i+6, n
    if group("duel") or group("exchange"):
        for i,task in enumerate(("duel-long","cross-long")):
            for suffix in ("","-reverse"):
                yield task+suffix,"all",i+10,n
                if group("exchange"):
                    yield task+suffix+"-noexchange","all",i+10,n
    if group("squad"):
        for i,task in enumerate(("squad","squad-wall","squad-range")):
            for suffix in ("","-reverse"):
                yield task+suffix,"all",i+15,n
    if group("pursuit"):
        for i,task in enumerate(("squad-long","squad-wall-long","squad-range-long")):
            for suffix in ("","-reverse"):
                yield task+suffix,"all",i+15,n
    if group("sensors"):
        for suffix in ("-nosense","-passive","-wide","-noskill","-noevidence"):
            yield "squad"+suffix,"all",15,n
    if group("skills"):
        for suffix in ("","-noskill","-nosense"):
            yield "abilities-cycle"+suffix,"all",8,n
    if group("control"):
        for i,task in enumerate(("defense","recover","split","hold","reinforce")):
            yield task,"all",i+20,n
    if group("triage"):
        for ward in ("clean","left","right"):
            for suffix in ("","-nosense","-conceal","-nosurvey"):
                yield "triage-"+ward+suffix,"2",50,n
    if group("relay"):
        for i,task in enumerate(("run","wall","return")):
            yield "relay-"+task,"all",51+i,n
            yield "relay-"+task+"-norelay","all",51+i,n
    if group("formation"):
        for label,task,offset in (("squad","squad",15),("objectives","contest",28)):
            for side in ("","-reverse"):
                if not group(label):
                    yield task+side,"all",offset,n
                yield task+side+"-noformation","all",offset,n
                yield task+side+"-pvp","all",offset,n
    if group("objectives"):
        for suffix in ("","-reverse"):
            yield "contest"+suffix,"all",28,n
    if group("flags"):
        for i,variant in enumerate(("","-trio","-wall")):
            for side in ("","-reverse"):
                task="contest-flags"+variant+side
                yield task,"all",54+i,n
                if not variant:
                    yield task+"-norelay","all",54+i,n
                yield task+"-noescort","all",54+i,n
    if group("trios"):
        for suffix in ("","-reverse"):
            yield "squad-trio"+suffix,"all",26,n
            yield "contest-trio"+suffix,"all",27,n
    if "rivals" in opt.groups or (opt.opponent and "all" in opt.groups):
        if not opt.opponent:
            raise ValueError("Neural rivals require --opponent")
        for i,task in enumerate(("duel-long","cross-long","squad","squad-wall","contest")):
            for suffix in ("","-reverse"):
                yield task+suffix+"-spar","all",32+i,n
    if group("tactics"):
        yield "micro","all",30,n
    if group("relief"):
        yield "relief","all",30,n
    if group("memory"):
        yield "paired","all",31,n
    if group("longbow"):
        for i,task in enumerate(("distant","distant-uphill","distant-downhill","approach","retreat","brake")):
            for control in ("","-nolead","-nocarry"):
                yield "marks-"+task+control,"1",70+i,n
    if group("perch"):
        for i,task in enumerate(("short","mid","level","uphill","downhill","deep","sprint","evade","brake")):
            for control in ("","-nolead"):
                yield "marks-perch-"+task+control,"1",80+i,n
    if group("equipment"):
        # Include held and moving firing lines, real passive shields and
        # ordinary practice posts. No opponent chooses actions in this set.
        for i,task in enumerate(("perch-watch","perch-watch-armed","perch-watch-armed-deep",
                                 "perch-watch-deep","perch-watch-mid","perch-armed-deep",
                                 "perch-armed-level","perch-armed-sprint","distant-armed",
                                 "sprint-armed","crossing-armed")):
            yield "marks-"+task,"1",110+i,n
    if group("footwork"):
        for i,task in enumerate(("drift-post-short","drift-post","drift-post-deep","drift-post-uphill",
                                 "drift-post-downhill","drift-crossing","drift-sprint","drift-evade",
                                 "post","post-deep")):
            for control in ("","-nocarry"):
                yield "marks-"+task+control,"1",90+i,n
    if group("march"):
        for i,task in enumerate(("post-mid","post","post-deep","post-uphill","post-downhill",
                                 "crossing","sprint","evade")):
            for control in ("","-nocarry"):
                yield "marks-march-"+task+control,"1",100+i,n
    if group("range"):
        for i,task in enumerate(("strafe","crossing","uphill","downhill","sprint","evade","cover")):
            yield "marks-"+task,"1",40+i,n
        for control in ("-noaim","-passive","-wide","-nosense","-nolead","-nocarry"):
            yield "marks-strafe"+control,"1",40,n
        for i,task in enumerate(("crossing","uphill","downhill","sprint","evade","cover")):
            yield "marks-"+task+"-nolead","1",41+i,n
        for i,task in enumerate(("strafe","crossing","uphill","downhill","sprint","evade","cover")):
            yield "marks-"+task+"-steady","1",40+i,n


def summarize(rows):
    out={"episodes":len(rows)}
    if "ability" in rows[0]:
        for key in ("opportunities","choices","casts","outcomes"):
            out[key]=sum(r[key] for r in rows)
            out[key+"_rounds"]=sum(r[key]>0 for r in rows)
        out["successes"]=out["outcomes_rounds"]
    elif "alive" in rows[0]:
        out["successes"]=sum(x["passed"] for x in rows)
        out["mean_health"]=[round(statistics.mean(x["hp"][t] for x in rows),3) for t in (0,1)]
        out["mean_damage"]=[round(statistics.mean(x["damage"][t] for x in rows),3) for t in (0,1)]
        out["mean_healing"]=[round(statistics.mean(x["healing"][t] for x in rows),3) for t in (0,1)]
        if rows[0]["kind"] in ("duel","squad","cross"):
            out["wins"]=out["successes"]
            out["losses"]=sum(x["alive"][1]>0 and not x["alive"][0] for x in rows)
            out["draws"]=len(rows)-out["wins"]-out["losses"]
            out["ahead_at_timeout"]=sum(min(x["alive"])>0 and x["hp"][0]>x["hp"][1] for x in rows)
        else:
            if rows[0]["kind"]=="contest":
                out["mean_score"]=[round(statistics.mean(x["scores"][t] for x in rows),3) for t in (0,1)]
                out["draws"]=sum(x["scores"][0]==x["scores"][1] for x in rows)
                out["losses"]=len(rows)-out["successes"]-out["draws"]
            for field in ("defended","captured","interrupted","use_requests","use_accepted"):
                out[field]=sum(x[field] for x in rows)
    elif "score" in rows[0]:
        out["totals"]={k:sum(x["score"][k] for x in rows) for k in rows[0]["score"]}
        out["any_hit"]=sum(x["score"]["hits"]>0 for x in rows)
        out["primary_damaged"]=sum(x["damage"]>0 for x in rows)
        out["moving_hit"]=sum(x["score"]["moving_hits"]>0 for x in rows)
        out["observed_moving"]=sum(x["target_metres"]>.05 and x["moving_ticks"]>0 for x in rows)
        out["healed"]=sum(x["score"]["hp_restored"]>0 for x in rows)
        out["deaths"]=sum(x["dead"] for x in rows)
    else:
        out["successes"]=sum(x["passed"] for x in rows)
        out["reasons"]=dict(collections.Counter(reason for r in rows for reason in r["failure_reasons"]))
    if "probe_requests" in rows[0]:
        out["probes"]=[sum(x["probe_requests"][i] for x in rows) for i in range(6)]
        out["unbound"]=sum(x["information"]["unbound"] for x in rows)
        out["receipts"]=[sum(x["information"]["ready_frames"][i] for x in rows) for i in range(6)]
    return out


def check(opt, item):
    task,role,offset,n=item
    seed=opt.seed+100000*offset
    paired=task=="paired"
    cmd=[opt.exe.resolve(),Path.cwd(),opt.source.resolve()]
    if paired:
        cmd=[sys.executable,"-B",Path(__file__).with_name("paired.py"),*cmd,opt.references.resolve()]
    else:
        cmd.append(task)
    cmd.extend([role,str(seed),str(n),str(opt.split)])
    if paired and opt.split==0:
        cmd.append("--ablate")
    if "-spar" in task:
        cmd.append(opt.opponent.resolve())
    if opt.case_threads>1 and task.split("-",1)[0] in SKIRMISHES:
        cmd.append(f"--case-threads={opt.case_threads}")
    if (opt.evidence.parent/"STOP_NEW_JOBS").exists():
        raise InterruptedError("STOP_NEW_JOBS")
    path=opt.evidence/(task+".jsonl")
    with path.open("xb") as out,(opt.evidence/(task+".err")).open("xb") as err:
        subprocess.run(cmd,check=True,stdout=out,stderr=err,creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
    with path.open() as f:
        rows=[json.loads(line) for line in f]
    group=task.split("-")[0] in ("squad","contest","hold","split","reinforce")
    cycle=task.startswith("abilities-cycle")
    repeats=(6 if opt.split==0 else 2) if paired else 9 if task=="micro" else 3 if cycle else 1
    expected=n*(1 if group or role!="all" else len(ROLES))*repeats
    if len(rows)!=expected:
        raise RuntimeError(f"{task} missing cases, expected {expected}, got {len(rows)}")
    subset=collections.defaultdict(list)
    for row in rows:
        if "-spar" in task:
            rival=row["opponent"]
            if (rival["missed"] or rival["updates"] or rival["information"]["unbound"] or
                {int(r):v for r,v in rival["banks"].items()}!=opt.rivals):
                raise RuntimeError("Unexpected rival identity or trajectory")
        if (int(row["seed"])>>30 != opt.split or row.get("missed",0) or row.get("updates",0) or
            row.get("teacher",0) or row.get("missed_native_decisions",0) or
            row.get("accepted_training_updates",0) or row.get("teacher_actions_executed",0) or
            row.get("recurrent_continuity_max_error",0) or not row.get("continuity",True) or
            not row.get("pair_current_packet_qualified",True) or row.get("information",{}).get("unbound",0) or
            opt.banks[row["role"]]!=row["bank"] or
            any(opt.banks[int(r)]!=value for r,value in row.get("banks",{}).items())):
            raise RuntimeError(f"{task} unqualified trajectory {row['seed']}")
        if paired:
            key=row["experiment"][:-1]
        elif cycle:
            key=row["ability"]
        else:
            key=row.get("scenario","team" if group else str(row["role"]))
        subset[key].append(row)
    result={"cases":len(rows),"sha256":sha(path),"by_task":{k:summarize(v) for k,v in subset.items()}}
    digest=coverage(task,rows,ROLES if role=="all" else (int(role),),seed,n,opt.split)
    if digest:
        result["start_sha256"]=digest
    if not paired:
        result["total"]=summarize(rows)
    (opt.evidence/(task+".json")).write_text(json.dumps(result,indent=2))
    print(task,len(rows),"complete",flush=True)
    return task,result


def main():
    ap=argparse.ArgumentParser()
    for name in ("source","exe","evidence","references"):
        ap.add_argument("--"+name,type=Path,required=name!="references")
    ap.add_argument("--partition",choices=PARTITIONS,required=True)
    ap.add_argument("--opponent",type=Path)
    ap.add_argument("--count",type=int,required=True)
    ap.add_argument("--seed",type=int,required=True)
    ap.add_argument("--workers",type=int,choices=(1,2),default=1)
    ap.add_argument("--case-threads",type=int,choices=(1,2,3,4),default=1,
                    help="Independent skirmishes or range starts in the same native process. Other cases stay serial.")
    ap.add_argument("--groups",nargs="+",default=["all"],
                    choices=["all","aim","drill","duel","squad","pursuit","sensors","skills","control",
                             "objectives","trios","rivals","tactics","memory","range","longbow","perch","footwork","march","triage","formation","exchange","relay","flags","relief","equipment"])
    opt=ap.parse_args()
    opt.split=PARTITIONS.index(opt.partition)
    if not (0<=opt.seed<990000000 and 0<opt.count<=1000):
        raise ValueError("Invalid seed or count")
    cases=list(schedule(opt))
    if len({x[0] for x in cases})!=len(cases):
        raise ValueError("Repeated task in schedule")
    if any(task=="paired" for task,*_ in cases) and (not opt.references or opt.references.exists()):
        raise ValueError("Memory comparisons need a fresh reference directory on registered local storage")
    if os.name=="nt":
        cmd="(Get-Process -Name 'curved*','field_*' -ErrorAction SilentlyContinue | Measure-Object).Count"
        active=int(subprocess.check_output(["powershell.exe","-NoProfile","-Command",cmd],text=True,
                                           creationflags=subprocess.CREATE_NO_WINDOW).strip())
        if active+opt.workers>2:
            raise RuntimeError("Native experiment slots in use")
    opt.evidence.mkdir(parents=True)
    files={r:opt.source/f"role-{r}.field" for r in ROLES}
    opt.banks={r:str(int.from_bytes(f.read_bytes()[24:32],"little")) for r,f in files.items()}
    info={"command":sys.argv,"partition":opt.partition,"cases":cases,"executable":sha(opt.exe),"seed":opt.seed,
          "scripts":{f.name:sha(f) for f in Path(__file__).parent.glob("*.py")},
          "banks":opt.banks,"model_sha256":{r:sha(f) for r,f in files.items()}}
    if opt.opponent:
        others={r:opt.opponent/f"role-{r}.field" for r in ROLES}
        opt.rivals={r:str(int.from_bytes(f.read_bytes()[24:32],"little")) for r,f in others.items()}
        info["rivals"]=opt.rivals
        info["opponent_sha256"]={r:sha(f) for r,f in others.items()}
    (opt.evidence/"manifest.json").write_text(json.dumps(info,indent=2))
    with concurrent.futures.ThreadPoolExecutor(max_workers=opt.workers) as pool:
        jobs=[pool.submit(check,opt,item) for item in cases]
        try:
            result=dict(x.result() for x in jobs)
        except BaseException:
            for x in jobs:x.cancel()
            raise
    if info["model_sha256"]!={r:sha(f) for r,f in files.items()} or info["executable"]!=sha(opt.exe):
        raise RuntimeError("Executable or roster changed during verification")
    if opt.opponent and info["opponent_sha256"]!={r:sha(f) for r,f in others.items()}:
        raise RuntimeError("Rival roster changed during verification")
    comparisons(result)
    (opt.evidence/"summary.json").write_text(json.dumps(result,indent=2,allow_nan=False))
    print(sum(v["cases"] for v in result.values()),"qualified episodes",flush=True)


if __name__=="__main__":
    main()
