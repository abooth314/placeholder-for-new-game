"""Isolate a changed skill lesson in a completed randomized Field comparison.

First reproduce the old chooser at every checkpoint. Then refit it using
the revised lesson. No change to any of the other learned modules, initial
tensors, optimizer settings, native binary, opening or rival is allowed.
"""
import argparse
import copy
import json
from pathlib import Path
import struct
from types import SimpleNamespace

from layout import MAGIC, digest, head_slice
from optimizer_duels import evaluate, replay, summarize
from optimizer_play import ARMS, sha, verified
from optimizer_report import expect, paired, write_report


def save(path, value):
    with path.open("x",encoding="utf-8") as f:
        json.dump(value,f,indent=2,allow_nan=False)


def transplant(raw, seed, layer):
    magic,version,role,initial,size,checksum = struct.unpack("<8sIIIIQ",raw[:32])
    region = head_slice("skill")
    expect((magic,version,role,initial,size)==(MAGIC,22,1,seed,71418) and
           len(raw)==32+4*size and digest(raw[32:])==checksum, "Expected an intact v22 archer")
    expect(len(layer)==4*(region.stop-region.start), "Wrong dimensions for skill lesson")
    data = raw[32:32+4*region.start] + layer + raw[32+4*region.stop:]
    return raw[:24]+struct.pack("<Q",digest(data))+data


def train(opt, study):
    import torch
    import fit
    from field_net import make_model, read_into
    from optimizer_pair import FRACTIONS, fit_pair
    torch.set_num_threads(2)
    torch.use_deterministic_algorithms(True)
    torch.set_float32_matmul_precision("highest")
    design = study["design"]
    settings = SimpleNamespace(data_seed=design["data_seed"], device=torch.device("cuda"),
                               batch=design["batch"],bow=design["lessons"],
                               decay=design["ema"]["decay"],gain=design["ema"]["gain"])
    index = list(design["modules"]).index("skill")
    steps = design["modules"]["skill"]
    expect(index==list(fit.SCHEDULE).index("skill") and design["torch"]==str(torch.__version__),
           "Skill draw stream or training runtime changed")
    expect(not opt.fit.exists() and not opt.candidates.exists(), "Choose fresh evidence and model paths")
    opt.fit.mkdir()
    opt.candidates.mkdir()
    plan = dict(parent=sha(opt.report.read_bytes()),reference=sha((opt.duels/"results.json").read_bytes()),
                seeds=design["seeds"],practice="opening",reproduce="original",steps=steps,
                checkpoints=[25,100],metric="Scripted victories at 100%, then at 25%",
                sources={p.name:sha(p.read_bytes()) for p in Path(__file__).parent.glob("*.py")})
    save(opt.fit/"plan.json",plan)
    written = {}
    draw = {}
    for idx,run in enumerate(study["runs"]):
        seed = run["seed"]
        source = opt.models/str(seed)
        log = opt.fit/str(seed)
        log.mkdir()
        dest = opt.candidates/str(seed)
        dest.mkdir()
        verified(source/"initial.field",run["initial"])
        master = make_model()
        expect(read_into(master,1,source/"initial.field",extend_v22=True)==seed,"Wrong initial archer")
        previous = json.loads((opt.training/str(seed)/"skill.json").read_bytes())
        for practice in ("original","opening"):
            if (opt.fit.parent/"STOP_NEW_JOBS").exists():
                raise InterruptedError("STOP_NEW_JOBS")
            nets = {a:{"skill":copy.deepcopy(master["skill"]).to(settings.device)} for a in ARMS}
            store = {(a,p):{"skill":copy.deepcopy(master["skill"])} for a in ARMS for p in FRACTIONS}
            row = fit_pair(settings,nets,"skill",steps,store,(idx+index)%2,skill_practice=practice)
            save(log/(practice+".json"),row)
            sample = [row["heldout"]]+[v.get("batch_sha256") for v in row["checks"].values()]
            expect(sample==draw.setdefault(practice,sample) and row["initial"]==previous["initial"],
                   "Changed initial weights or data stream")
            if practice=="original":
                expect(row["heldout"]==previous["heldout"], "Original lesson changed")
            for (arm,stamp),m in store.items():
                key = f"{arm}-{stamp}"
                raw = verified(source/(key+".field"),run["checks"][key]["sha256"])
                layer = torch.cat([p.detach().flatten() for p in m["skill"].parameters()])
                expect(torch.isfinite(layer).all() and layer.abs().max()<=64, "Unbounded chooser")
                data = layer.numpy().astype("<f4").tobytes()
                if practice=="original" or stamp==0:
                    expect(transplant(raw,seed,data)==raw, f"Failed to reproduce {seed} {key}")
                elif stamp in plan["checkpoints"]:
                    path = dest/(key+".skill")
                    path.write_bytes(data)
                    written[f"{seed}/{key}"] = sha(data)
            print(seed,practice,round(row["paired_seconds"],2),"s",flush=True)
    expect(draw["original"]!=draw["opening"], "Lesson did not change")
    save(opt.fit/"complete.json",dict(plan=sha((opt.fit/"plan.json").read_bytes()),files=written))


def compare_lessons(baseline, result):
    """Pair each optimizer with itself, regardless of evaluation order."""
    def outcomes(records):
        scores = {}
        for row in records:
            key = row["seed"],row["arm"],row["percent"]
            expect(key not in scores, "Repeated lesson record")
            scores[key] = tuple(sum(s[k] for s in row["scores"].values()) for k in ("wins","fights"))
        return scores
    a,b = (outcomes(study["records"]) for study in (baseline,result))
    plan = baseline["plan"]
    expected = {(s,arm,p) for s in plan["seeds"] for arm in ARMS for p in plan["fractions"]}
    expect(set(a)==set(b)==expected, "Incomplete lesson pairing")
    changes = {}
    for percent in plan["fractions"]:
        for arm in ARMS:
            keys = [(s,arm,percent) for s in plan["seeds"]]
            expect(all(a[k][1]==b[k][1]>0 for k in keys), "Changed lesson start count")
            diff = [b[k][0]-a[k][0] for k in keys]
            changes[f"{percent}-{arm}"] = dict(
                before=sum(a[k][0] for k in keys), after=sum(b[k][0] for k in keys),
                differences=diff, rate=paired([d/a[k][1] for k,d in zip(keys,diff,strict=True)]))
    return changes


def play(opt, study, baseline):
    spec = json.loads((opt.fit/"complete.json").read_bytes())
    design = json.loads(verified(opt.fit/"plan.json",spec["plan"]))
    control = baseline["plan"]
    expect(design["seeds"]==control["seeds"] and design["parent"]==sha(opt.report.read_bytes()) and
           design["reference"]==sha((opt.duels/"results.json").read_bytes()) and
           design["practice"]=="opening" and design["checkpoints"]==control["fractions"],
           "Changed comparison")
    def stable():
        expect(control["exe"]==sha(opt.exe.read_bytes()) and
               control["bots"]=={p.name:sha(p.read_bytes()) for p in Path("assets/core/bots").glob("*.lua")},
               "Changed lab or opponents")
    stable()
    opt.threads = control["threads"]
    plan = dict(control,lesson=sha((opt.fit/"complete.json").read_bytes()),reference=design["reference"])
    checks = {}
    def adjusted(folder,run,arm,percent,work):
        seed = run["seed"]
        key = f"{arm}-{percent}"
        raw = verified(folder/(key+".field"),run["checks"][key]["sha256"])
        data = verified(opt.candidates/str(seed)/(key+".skill"),spec["files"][f"{seed}/{key}"])
        model = transplant(raw,seed,data)
        info = dict(sha256=sha(model),bank=str(digest(model[32:])),verified=None)
        checks.setdefault(seed,{})[key] = info
        return model,info
    if opt.action=="play":
        opt.stage.mkdir()
        opt.evidence.mkdir()
        save(opt.evidence/"plan.json",plan)
        rows,starts = evaluate(opt,study,plan,adjusted)
        stable()
        expect(starts==baseline["starts"],"Placement changed")
        save(opt.evidence/"results.json",dict(plan=plan,starts=starts,records=rows,stats=summarize(rows,plan)))
    for run in study["runs"]:
        for arm in ARMS:
            for percent in control["fractions"]:
                adjusted(opt.models/str(run["seed"]),run,arm,percent,None)
    evidence = dict(plan=plan,starts=baseline["starts"],checks=checks)
    result = replay(opt.evidence,study,lesson=evidence)
    changes = compare_lessons(baseline,result)
    for key,entry in changes.items():
        print(key,entry["before"],entry["after"],entry["differences"])
    if opt.output:
        if opt.skills:
            study["skills"] = replay(opt.skills,study,opt.models,opt.duels)
        study.update(duels=baseline,lesson=result,lesson_comparison=changes)
        write_report(study,opt.output)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action",choices=["fit","play","verify"])
    for name in ("report","training","models","duels","fit","candidates","stage","evidence","exe"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--output",type=Path,help="New standalone report base path for verified trials")
    ap.add_argument("--skills",type=Path,help="Also replay and include the earlier skill swap")
    opt = ap.parse_args()
    if (opt.output and opt.action!="verify") or (opt.skills and not opt.output):
        ap.error("Use --output and optional --skills with verify")
    study = json.loads(opt.report.read_bytes())
    baseline = replay(opt.duels,study)
    if opt.action=="fit":
        train(opt,study)
    else:
        play(opt,study,baseline)


if __name__=="__main__":
    main()
