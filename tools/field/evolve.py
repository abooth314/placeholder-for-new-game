"""Mirrored, rank-weighted search over native combat policies, TRAIN only."""
import argparse
import json
import os
from pathlib import Path
import time
import sys

import numpy as np
import exchange

from simulator import ROLES, Simulator, baseline, sha
from search_space import dimensions, propose

SQUAD_MODES=("rank","squad","league","cohesion","capture","advance","pursuit",
             "flank","formation","concentrate","commit","escort","salvo")


def scenarios(rng, mode, role, rounds=1, final=False, *, tight=False):
    if mode in exchange.MODES:
        return exchange.scenarios(rng,mode,role,rounds,final,tight=tight)
    if mode=="salvo":
        side=str(rng.choice(["","-reverse"]))
        other="" if side else "-reverse"
        tasks=["squad"+side,"squad-range"+other,"squad-wall"+side,
               str(rng.choice(["squad-long","squad-spar","contest"]))+other]
        if final:
            tasks=[task+orientation for orientation in ("","-reverse") for task in
                   ("squad","squad-wall","squad-range","squad-long","squad-spar","contest")]
        return [(task,role,int(rng.integers(2000000,99000000)),rounds) for task in tasks]
    if mode=="opener":
        # Preserve early contact from either orientation, while testing
        # against a mix of reach, loadouts and the fixed rival roster.
        side=str(rng.choice(["","-reverse"]))
        other="" if side else "-reverse"
        tasks=[("duel-long"+side,3),("duel"+other,1),("cross-long"+other,6),
               ("duel-spar"+side,1)]
        if final:
            tasks=[(task+mirror,count) for mirror in ("","-reverse")
                   for task,count in (("duel-long",3),("duel-spar",2),("cross-long",6),("cross-spar",6))]
        return [(task,role,int(rng.integers(2000000,99000000)),count*rounds) for task,count in tasks]
    if mode=="charge":
        # Exercise both full-length and quick shots. Every pilot starts
        # with its usual mana and sees the same 12-second time limit.
        bands=(("post","post-uphill","post-downhill"),("post-short","post-short-uphill"),
               ("strafe","sprint","evade"),("perch-watch-short","perch-short"))
        cases=[]
        for group in bands:
            for task in group if final else [str(rng.choice(group))]:
                seed=int(rng.integers(2000000,99000000))
                for buddy in ("","wing-"):
                    cases.append(("marks-armed-"+buddy+task+"-charge",role,seed,rounds))
        return cases
    if mode=="stabilize":
        # Include controls in which a desire to strafe does not move
        # the pilot or where an imposed sidestep takes precedence.
        bands=(("armed-post","armed-post-uphill","armed-post-downhill"),
               ("armed-post-short","armed-post-short-downhill"),
               ("armed-strafe","armed-sprint","armed-evade"),
               ("drift-armed-post-motionaudit","drift-armed-short-motionaudit"),
               ("perch-armed-watch-short","perch-armed-short","perch-watch-short"))
        cases=[]
        for group in bands:
            for task in group if final else [str(rng.choice(group))]:
                seed=int(rng.integers(2000000,99000000))
                cases.append(("marks-"+task,role,seed,rounds))
                if task.startswith("armed-"):
                    cases.append(("marks-armed-wing-"+task[6:],role,seed,rounds))
        return cases
    if mode=="cast":
        # Free movement changes direction on a much shorter timescale
        # than the imposed sidestep. Sample both, with an actual ally
        # present or absent at the identical pair of starting positions.
        bands=(("post","post-uphill","post-downhill"),("post-short","post-short-downhill"),
               ("strafe","sprint","evade"),("drift-post-motionaudit","drift-short-motionaudit"))
        cases=[]
        for group in bands:
            tasks=group if final else [str(rng.choice(group))]
            for task in tasks:
                seed=int(rng.integers(2000000,99000000))
                prefix="drift-" if task.startswith("drift-") else ""
                for variant in ("","wing-"):
                    name="marks-"+prefix+"armed-"+variant+task.removeprefix(prefix)
                    cases.append((name,role,seed,rounds))
        return cases
    if mode=="bolt":
        # Facing a target behind its last position is different from
        # compensating for the shooter's own velocity. Score both.
        bands=[["evade","perch-evade-short","evade-armed"],
               ["sprint","perch-short-sprint","sprint-armed"],
               ["strafe","uphill","downhill","perch-short","perch-armed-short"],
               ["drift-short-motionaudit","drift-armed-short-motionaudit"],
               ["perch-watch-short","perch-armed-watch-short","perch-post-short"]]
        lanes=sum(bands,[]) if final else [str(rng.choice(g)) for g in bands]
        return [("marks-"+k,role,int(rng.integers(2000000,99000000)),
                 rounds*(2 if "drift" in k or "evade" in k else 1)) for k in lanes]
    if mode=="draw":
        # Real equipment engages combat readouts absent on a practice
        # post. Cover both a static duel and a closing or moving threat.
        groups=[["perch-watch-armed","perch-watch-armed-deep"],
                ["perch-armed-deep","perch-armed-sprint","perch-armed-level"],
                ["distant-armed","crossing-armed","sprint-armed"],
                ["perch-watch-deep","perch-watch","perch-watch-mid"],
                ["perch-deep","perch-sprint","drift-sprint"],
                ["evade","sprint","brake","march-crossing","drift-evade"]]
        lanes=sum(groups,[]) if final else [str(rng.choice(g)) for g in groups]
        return [("marks-"+k,role,int(rng.integers(2000000,99000000)),
                 rounds*(2 if "armed" in k else 1)) for k in lanes]
    if mode=="weave":
        # Give equal weight to unpredictable changes of direction from
        # each shooting stance. Reuse no episode across stances. Keep the
        # regular crossings and stops in the same population comparison.
        turns=["evade","perch-evade","drift-evade"]
        steady=[["brake","crossing","sprint"],["perch-brake","perch-level","perch-sprint"],
                ["drift-sprint","drift-crossing","drift-post"]]
        lanes=sum(steady,[]) if final else [str(rng.choice(group)) for group in steady]
        return [("marks-"+k,role,int(rng.integers(2000000,99000000)),
                 rounds*((4 if final else 2) if k in turns else 1)) for k in turns+lanes]
    if mode=="stride":
        if final:
            lanes=["drift-post-short","drift-post","drift-post-deep","drift-post-uphill",
                   "drift-post-downhill","drift-sprint","drift-crossing","drift-evade",
                   "post","post-deep","strafe","evade","crossing","distant","brake","approach"]
        else:
            lanes=["drift-post","drift-post-deep",
                   str(rng.choice(["drift-post-short","drift-post-uphill","drift-post-downhill"])),
                   str(rng.choice(["drift-sprint","drift-evade","drift-crossing"])),
                   str(rng.choice(["post","post-deep","brake"])),
                   str(rng.choice(["strafe","crossing","distant","sprint","evade","approach"]))]
        return [("marks-"+k,role,int(rng.integers(2000000,99000000)),rounds) for k in lanes]
    if mode in ("loft","juke"):
        # Anchor only the bow hand's owner. Mix in free movement so a good
        # stationary shot cannot be bought entirely at the cost of a chase.
        if final:
            lanes=["perch-"+k for k in ("short","mid","level","sprint","deep","uphill",
                                         "downhill","evade","brake")]
            lanes+=["strafe","sprint","crossing","retreat","approach","brake","evade"]
        elif mode=="loft":
            lanes=["perch-sprint","perch-deep","perch-level",
                   str(rng.choice(["perch-mid","perch-short","perch-brake"])),
                   str(rng.choice(["perch-uphill","perch-downhill"])),
                   str(rng.choice(["sprint","retreat","crossing","approach","strafe"]))]
        else:
            lanes=["perch-evade","evade","perch-brake",
                   str(rng.choice(["perch-sprint","perch-short","perch-level"])),
                   str(rng.choice(["brake","sprint","retreat","crossing"]))]
        return [("marks-"+k,role,int(rng.integers(2000000,99000000)),
                 rounds*(3 if mode=="juke" and k=="perch-evade" else 1)) for k in lanes]
    if mode in ("archery","precision","evasion"):
        lanes=["strafe","sprint","crossing","evade","cover","uphill","downhill"]
        if not final:
            lanes=["strafe","sprint","evade",str(rng.choice(["cover","crossing"])),
                   str(rng.choice(["uphill","downhill"]))]
        tasks=["marks-"+name for name in lanes]
        tasks+=(["contacts-broad","duel-range","cross-mix","cross-mix-spar"] if final else
                [str(rng.choice(["contacts-broad","duel-range","cross-mix","cross-mix-spar"]))])
        return [(task,role,int(rng.integers(2000000,99000000)),
                 rounds*(3 if mode=="evasion" and task=="marks-evade" else 1)) for task in tasks]
    if mode=="mastery":
        # The non-mixed cross task cycles through all six opponents, starting
        # at an offset determined by the role. Include both orientations at
        # selection and use a separate seed for each placement.
        side = rng.choice(["","-reverse"])
        other = "" if side else "-reverse"
        tasks = [("cross-long"+side,6), ("duel"+other,1),
                 (rng.choice(["duel-range","duel-spar","cross-mix-range","cross-mix-spar"])+side,1)]
        if final:
            tasks=[("cross-long",6),("cross-long-reverse",6),("cross-range",6),("cross-spar-reverse",6),
                   ("duel-long",1),("duel-long-reverse",1),("duel-spar",1),("duel-spar-reverse",1)]
        return [(task,role,int(rng.integers(2000000,99000000)),count*rounds) for task,count in tasks]
    if mode in ("flank","formation","concentrate","commit","escort"):
        side = rng.choice(["","-reverse"])
        other = "" if side else "-reverse"
        if mode=="escort":
            variants=["contest-flags"+s for s in ("","-trio","-wall","-spar")]
            tasks=[variants[0]+side,rng.choice(variants[1:3])+other,variants[3]+side]
        elif mode=="commit":
            tasks=["contest"+side,rng.choice(["contest-trio","contest-pvp"])+other,"contest-spar"+side]
            variants=["contest","contest-trio","contest-pvp","contest-spar"]
        else:
            # In a full lineup the units under study always get to play.
            # The validation cases keep the independently shuffled trios.
            tasks=["squad"+side,rng.choice(["squad-wall","squad-range","squad-pvp","contest"])+other,
                   "squad-spar"+side]
            variants=["squad","squad-wall","squad-range","squad-pvp","contest","squad-spar"]
        if final:
            tasks=[test+orientation for test in variants for orientation in ("","-reverse")]
        return [(task,role,int(rng.integers(2000000,99000000)),rounds) for task in tasks]
    if mode in ("cohesion","pursuit","capture","advance"):
        squad=mode in ("cohesion","pursuit")
        task = "squad" if squad else "contest"
        side = rng.choice(["","-reverse"])
        other = "" if side else "-reverse"
        extra = rng.choice(["-trio","-range","-wall"]) if squad else "-trio"
        tasks = [task+side,task+extra+other,task+"-spar"+side]
        if final:
            tests=["","-trio","-spar"]+(["-range","-wall"] if squad else [])
            tasks=[task+kind+orientation for kind in tests for orientation in ("","-reverse")]
        return [(test,role,int(rng.integers(2000000,99000000)),rounds) for test in tasks]
    team = mode in ("rank","squad","league")
    if team:
        tasks = ["squad","squad-reverse"]
        if final:
            tasks += ["squad-range","squad-wall-reverse","squad-reverse-range","squad-wall"]
        else:
            # One mirrored format per generation, with fresh combat starts.
            suffix = rng.choice(["","","-range","-wall"])
            tasks = [t+suffix for t in tasks]
        if mode=="league":
            if final:
                tasks += ["squad-spar","squad-spar-reverse","contest","contest-reverse",
                          "contest-trio","contest-trio-reverse","contest-spar","contest-spar-reverse"]
            else:
                side = rng.choice(["","-reverse"])
                opposite = "" if side else "-reverse"
                tasks = [tasks[0]+side,"squad-spar"+opposite,"squad-spar-trio"+side,
                         "contest-spar"+side,rng.choice(["contest","contest-trio"])+opposite]
    else:
        primary = "duel-long" if role in (0,2) else "duel"
        tasks = [primary,primary+"-reverse","duel-range","cross-mix","cross-mix-reverse"]
        if mode=="distance":
            tasks = ["duel-range","cross-mix-range","cross-mix-reverse","cross-mix"]
        if mode=="skirmish":
            tasks = [primary,"cross-mix","cross-mix-reverse","cross-mix-range","cross-mix-wall"]
        if mode=="counter":
            tasks = [primary,"cross-mix-long","cross-mix-reverse","duel-spar","cross-mix-spar",
                     "cross-mix-spar-reverse","cross-mix-range"]
        if final:
            tasks += ["mixed","contacts-broad"]
    return [(task,role,int(rng.integers(2000000,99000000)),rounds) for task in tasks]


def grade(row, objective="margin"):
    if "score" in row:
        s=row["score"]
        if row["task"]=="marks":
            # Hit count, accuracy after resolution, damage and time to first
            # impact prevent waiting out the round for a single easy shot.
            if not s["hits"]:
                return -2.5
            hits=s["hits"] if row.get("setup",{}).get("post") else s["moving_hits"]
            if row["role"]==3:
                # A pulse or rune contributes to total damage. Neither
                # earns any credit for a projectile that flew wide.
                if row.get("experiment","").endswith("-charge"):
                    return (s["bolt_hit_damage_before_mitigation"]/40. +
                            .45*s["projectile_hits"]/s["resolved"] - .23*min(1.,row["first_hit"]/180))
                return 2.4*s["projectile_hits"]/s["resolved"]+2.6*min(1.25,hits/4)-.36*min(1.,row["first_hit"]/180)
            return (2.6*s["hits"]/s["resolved"] + 2.4*min(1.25,hits/10) +
                    .9*min(1.25,row["damage"]/230) - .8*min(1.,row["first_hit"]/180))
        if row["role"]==2 and row["task"]=="mixed":
            return 2.*min(1.,s["hp_restored"]/45.)-.75*(not s["heals"])
        ready=max(s["attempts"],s["resolved"],1)
        hits=s["hits"]
        return (1.5*min(1.,hits/ready) + min(1.,hits/6.) -
                (1.5 if not hits else 0.) - min(.5,row["first_hit"]/300.))
    strength = [sum(p["health"] for p in row["start"] if p["team"]==t) for t in (0,1)]
    hp = [row["hp"][t]/strength[t] for t in (0,1)]
    alive = row["alive"]
    outcome = int(alive[0]>0 and not alive[1])-int(alive[1]>0 and not alive[0])
    if objective=="victory":
        # A pilot that runs until timeout can retain all its health while
        # scoring no kills. Keep a small draw advantage over a loss and
        # provide a dense signal for wearing the opponent down. Use actual
        # points to resolve control games even when one team is wiped out.
        if row["kind"]=="contest":
            a,b=row["scores"]
            outcome=int(a>b)-int(a<b)
            if row.get("flag_rules"):
                # Up to three confirmed deliveries. Grabbing and dropping
                # the same flag repeatedly earns nothing.
                progress=1.6*(a-b)/3.+1.05*(hp[0]-hp[1])
            else:
                progress=1.35*(a-b)/max(20,a+b)+.45*(hp[0]-hp[1])
        else:
            progress=1.15*(1-hp[1])+.42*hp[0]
            if row["kind"]=="squad":
                size=sum(p["team"]==1 for p in row["start"])
                progress+=.65*(alive[0]-alive[1])/size
            elif row.get("armed_frames",0):
                # Give short-range pilots a gradient toward closing the gap,
                # including against opponents who backpedal for a whole game.
                ratio=max(1.,row["closest_reach_ratio"])
                progress+=.55/ratio+.24*min(1.,row["in_reach_frames"]/12.)
                if outcome==0 and not row["damage"][0]:
                    progress-=.8
            if outcome>0:
                progress+=.23*(1-min(row["ticks"],720)/720)
        return 6.*int(outcome>0)-1.1*int(outcome<0)+progress
    if row["kind"]=="contest":
        a,b=row["scores"]
        # Reward confirmed points, modestly preferring units remaining in play.
        return 2.45*((a>b)-(a<b))+3.3*(a-b)/max(20,a+b)+1.1*(hp[0]-hp[1])
    if row["kind"]=="squad":
        # Time-limited skirmishes may end with a concealed survivor. Credit
        # battlefield advantage separately from a true elimination.
        return 2.0*outcome + .57*(alive[0]-alive[1]) + 3.0*(hp[0]-hp[1]) + .04*row["healing"][0]/30.
    return 2.55*outcome + 1.7*(hp[0]-hp[1]) + .4*(1-hp[1]) + outcome*.3*(1-min(row["ticks"],720)/720)


def winner_counts(rows):
    return {"all":sum(r["passed"] for r in rows),
            "scripted":sum(r["passed"] for r in rows if "-spar" not in r["experiment"])}


def select_finalist(scores, rows, objective):
    if objective=="margin":
        return int(np.argmax(scores))
    # Compare exact wins with the parent across the matched training panel
    # and on its scripted subset. Never publish a pure draw exploit as a
    # promotion merely because it changed the health or timeout margins.
    parent=winner_counts(rows[0])
    winners=[winner_counts(run) for run in rows]
    keep=[i for i,v in enumerate(winners) if all(v[k]>=n for k,n in parent.items())]
    return max(keep,key=lambda i:scores[i])


def brief(rows, objective="margin"):
    matches=[r for r in rows if "alive" in r]
    return dict(n=len(rows),fitness=round(float(np.mean([grade(r,objective) for r in rows])),6),
                engage_travel=sum(r["cadence"]["engage_travel"] for r in matches),
                wins=sum(r["passed"] for r in matches),
                losses=sum(r["scores"][1]>r["scores"][0] if r["kind"]=="contest" else
                           not r["alive"][0] and r["alive"][1]>0 for r in matches),
                fights=len(matches),advantage=sum(r["hp"][0]>r["hp"][1] for r in matches),
                drills=[r["score"]["hits"] for r in rows if "score" in r])


def evolve(opt, sim, role, initial, journal):
    rng = np.random.default_rng(opt.seed + 617*role)
    basis = exchange.dimensions(opt.mode,role,tight=True) if opt.tight else dimensions(opt.mode,role)
    n=len(basis)
    reference = np.zeros(n)
    mean, incumbent = reference.copy(), reference.copy()
    spreads = np.ones(n)
    archive = []
    started=time.perf_counter()
    count=0
    def evaluate(tag, candidates, cases):
        nonlocal count
        pop=[propose(basis,z,initial) for z in candidates]
        runs=sim.run(cases,pop)
        if opt.mode in exchange.MODES:
            for run in runs:
                exchange.check(opt.mode,run,panel=tag=="panel")
        count+=sim.executed
        scores=np.array([np.mean([grade(row,opt.objective) for row in rows]) for rows in runs])
        adjusted=scores - .028*np.mean(np.square(candidates),axis=1)
        # Preserve native outcomes and the source identity of each evaluation.
        record={"role":role,"stage":tag,"cases":cases,"fitness":scores.tolist(),
                "starts_sha256":sim.starts,
                "first_actor_refs":[[x["start"][0]["ref"] if isinstance(x["start"],list)
                                     else x["start"]["ref"] for x in rows] for rows in runs],
                "executed":sim.executed,"scored":sum(len(v) for v in runs),
                "candidate_banks":[rows[0].get("banks",{str(role):rows[0]["bank"]}) for rows in runs],
                "digests":[[x["world_digest"] for x in rows] for rows in runs],
                "outcomes":[brief(rows,opt.objective) for rows in runs]}
        if opt.objective=="victory":
            record["wins"]=[winner_counts(rows) for rows in runs]
        if opt.mode=="escort":
            if any(not r.get("flag_rules") for rows in runs for r in rows):
                raise ValueError("Missing opposed flag match")
            record["deliveries"]=[[sum(r["scores"][i] for r in rows) for i in (0,1)] for rows in runs]
            record["visible_thieves"]=[sum(r["escort"]["thief"] for r in rows) for rows in runs]
            record["selected_thieves"]=[sum(sum(r["escort"]["selected_thief"]) for r in rows) for rows in runs]
        if opt.mode in exchange.MODES:
            column=exchange.MODES.index(opt.mode)
            record["exposure"]=[sum(x["signals"][column] for x in rows) for rows in runs]
            if all("in_reach_frames" in r for run in runs for r in run):
                record["reached"]=[sum(r["in_reach_frames"]>0 for r in rows) for rows in runs]
                record["dealt"]=[sum(r["damage"][0]>0 for r in rows) for rows in runs]
        journal.write(json.dumps(record,separators=(",",":"))+"\n")
        journal.flush()
        return adjusted, runs
    for gen in range(opt.generations):
        fraction=gen/max(1,opt.generations-1)
        sigma=opt.sigma*(1-.67*fraction)
        noise=rng.standard_normal((opt.population//2,n))*spreads*sigma
        noise*=rng.random(noise.shape) < .78
        samples=np.clip(np.concatenate((mean+noise,mean-noise)), -3.,3.)
        if gen>0:
            samples[-2:]=np.clip(incumbent + noise[:2]*.5,-3.,3.)
        population=np.concatenate(([reference,incumbent,mean],samples))
        common=scenarios(rng,opt.mode,role,opt.repeats,tight=opt.tight)
        scores,rows=evaluate(gen,population,common)
        order=np.argsort(-scores,kind="stable")
        top=order[:max(3,opt.population//3)]
        mass=np.log(len(top)+.5)-np.log(np.arange(len(top))+1.)
        mass/=mass.sum()
        center=np.average(population[top],axis=0,weights=mass)
        spread=np.sqrt(np.average((population[top]-center)**2,axis=0,weights=mass))
        spreads=np.clip(.8*spreads+.2*spread/max(.1,sigma),.45,1.5)
        mean=.24*mean+.76*center
        incumbent=population[order[0]].copy()
        archive.append((float(scores[order[0]]-scores[0]),incumbent))
        if (gen+1)%max(1,opt.generations//6)==0 or gen==0:
            print("Generation",gen+1,"role",role,"episodes",count,"base",round(scores[0],2),
                  "best",round(scores[order[0]],2),brief(rows[order[0]],opt.objective),"sec",round(time.perf_counter()-started,1),
                  flush=True)
    finalists=[reference,incumbent,mean]
    for _,z in sorted(archive,key=lambda r:-r[0]):
        if len(finalists)>=opt.finalists:
            break
        if all(np.linalg.norm(z-v)>.3 for v in finalists):
            finalists.append(z)
    common=scenarios(rng,opt.mode,role,opt.panel,True,tight=opt.tight)
    scores,rows=evaluate("panel",finalists,common)
    best=select_finalist(scores,rows,opt.objective)
    print("Panel",role,"source",brief(rows[0],opt.objective),"selected",best,brief(rows[best],opt.objective),flush=True)
    model={"source_role":role,"selected":best,"candidates":[propose(basis,v,initial) for v in finalists],
           "weights":[v.tolist() for v in finalists],"dimensions":[name for name,_ in basis],
           "fitness":scores.tolist(),"episodes":count,"seconds":time.perf_counter()-started}
    (opt.models/f"selection-{role}.json").write_text(json.dumps(model,indent=1))
    return model


def main():
    ap=argparse.ArgumentParser()
    for name in ("source","exe","models","evidence"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--opponent",type=Path,help="Fixed rival for -spar tasks, default uses an unchanged source copy")
    ap.add_argument("--mode",choices=["duel","distance","skirmish","counter","mastery","opener",
                                      "archery","precision","evasion","loft","juke","stride","weave","draw","bolt","cast","stabilize","charge",
                                      *SQUAD_MODES,*exchange.MODES],default="duel")
    ap.add_argument("--roles",type=int,nargs="+",default=list(ROLES),choices=ROLES)
    ap.add_argument("--workers",type=int,choices=(1,2),default=1)
    ap.add_argument("--case-threads",type=int,choices=range(1,5),default=1,
                    help="Parallel starts of one candidate in one skirmish or bow range process")
    ap.add_argument("--seed",type=int,default=18086101)
    ap.add_argument("--population",type=int,default=12)
    ap.add_argument("--generations",type=int,default=16)
    ap.add_argument("--sigma",type=float,default=.93)
    ap.add_argument("--tight",action="store_true",
                    help="Train only the under-ten-metre bow responses to one equipment cue")
    ap.add_argument("--repeats",type=int,default=1)
    ap.add_argument("--panel",type=int,default=6)
    ap.add_argument("--finalists",type=int,default=6)
    ap.add_argument("--objective",choices=("margin","victory"),default="margin",
                    help="Use victory for combat-only searches with a win floor on the training panel")
    opt=ap.parse_args()
    if opt.tight and (opt.roles!=[1] or opt.mode not in exchange.MODES):
        raise ValueError("Use --tight with --roles 1 and one vs-* equipment cue")
    if opt.objective=="victory" and opt.mode not in (*SQUAD_MODES,*exchange.MODES,"mastery","opener"):
        raise ValueError("Victory search requires exclusively competitive games")
    if opt.case_threads>1 and (opt.workers!=1 or opt.mode not in (
            *SQUAD_MODES,*exchange.MODES,"mastery","opener","loft","juke","stride","weave","draw","bolt","cast","stabilize","charge")):
        raise ValueError("Case threads require one process and compact combat or bow range exercises")
    if (opt.population%2 or opt.population<4 or min(opt.repeats,opt.panel,opt.generations)<1 or
            opt.finalists<3 or not np.isfinite(opt.sigma) or opt.sigma<=0 or len(set(opt.roles))!=len(opt.roles)):
        raise ValueError("Invalid search budget")
    if opt.mode in SQUAD_MODES:
        opt.roles=[0]
    if opt.mode in ("archery","precision","evasion","loft","juke","stride","weave","draw"):
        opt.roles=[1]
    if opt.mode in ("bolt","cast","stabilize","charge"):
        opt.roles=[3]
    initial=baseline(opt.source)
    opt.models.mkdir(parents=True,exist_ok=False)
    opt.evidence.mkdir(parents=True,exist_ok=False)
    manifest={"command":sys.argv,"optimizer":"mirrored elite search","split":"training only",
              "parameters":{k:str(v) if isinstance(v,Path) else v for k,v in vars(opt).items()},
              "numpy":np.__version__,"exe":sha(opt.exe),
              "models":{str(r):sha(opt.source/f"role-{r}.field") for r in ROLES},
              "scripts":{f.name:sha(f) for f in Path(__file__).parent.glob("*.py")}}
    manifest["opponents"]={str(r):sha((opt.opponent or opt.source)/f"role-{r}.field") for r in ROLES}
    (opt.evidence/"manifest.json").write_text(json.dumps(manifest,indent=2))
    with (opt.evidence/"history.jsonl").open("x") as journal, Simulator(opt) as sim:
        for role in opt.roles:
            evolve(opt,sim,role,initial,journal)
    for name,folder in (("models",opt.source),("opponents",opt.opponent or opt.source)):
        if {str(r):sha(folder/f"role-{r}.field") for r in ROLES}!=manifest[name]:
            raise RuntimeError(f"Training inputs changed during the run ({name})")
    if sha(opt.exe)!=manifest["exe"]:
        raise RuntimeError("Native worker changed during the run")
    complete={"manifest":sha(opt.evidence/"manifest.json"),"history":sha(opt.evidence/"history.jsonl"),
              "selections":{str(r):sha(opt.models/f"selection-{r}.json") for r in opt.roles}}
    (opt.evidence/"complete.json").write_text(json.dumps(complete,indent=2))


if __name__=="__main__":
    main()
