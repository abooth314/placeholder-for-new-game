"""Fit only the final two look rates with native, training-partition shot errors.

The fit is a one-step approximation. A weight update can change subsequent
inputs and shot timing, so always evaluate in fresh, closed-loop episodes.
"""
import argparse
from collections import Counter
import gzip
import json
import math
from pathlib import Path
import sys

import numpy as np

from bundle import describe, read
from layout import BASE, EXTRA, OFFSETS
from release_data import sha, tasks, validate


def example(source, shot, aim_height=1.):
    """Correction to pre-tanh look logits, using the single launch tick."""
    distance = shot["range"]
    if (not shot["visible"] or shot["shield"] or shot["samples"] < 1 or shot["closest"] < 0
            or shot["span"] < .6*distance or distance < 4 or source["turn_rate"] <= 0):
        return None
    scale = 30/source["turn_rate"]
    target = []
    for axis, error in (("yaw","miss_side"), ("pitch","miss_up")):
        raw = source[axis]
        motion = math.tanh(raw)
        if abs(motion) > .9:
            return None
        # Positive east and up misses need a smaller yaw and pitch.
        # The audit measures against a point 1 m above the feet. There
        # can be empty space between the legs below the waist.
        miss = shot[error] - (aim_height-1. if axis=="pitch" else 0.)
        corrected = motion - math.atan2(miss,distance)*scale
        delta = math.atanh(min(.92,max(-.92,corrected))) - raw
        target.append(min(.65,max(-.65,delta)))
    return target


def samples(folder, roster, role, aim_height=1.):
    manifest = json.loads((folder/"manifest.json").read_text(encoding="utf-8"))
    bank = next(b for b in roster["banks"] if b["role"]==role)
    path = folder/"shots.jsonl.gz"
    if (manifest["role"] != role or manifest["split"] != 0 or manifest["models"] != roster or
            manifest["bank"] != bank or manifest["sha256"] != sha(path)):
        raise ValueError("Incompatible training evidence")
    rows, labels, groups = [], [], []
    counts, records = Counter(), set()
    with gzip.open(path, "rt", encoding="utf-8") as f:
        for lane, item in zip(tasks(role),manifest["plan"],strict=True):
            name = "marks-"+lane+"-calibrate"+("-motionaudit" if lane.startswith("drift-") else "")
            if item["task"] != name or item["n"] <= 0:
                raise ValueError("Invalid native shot plan")
            resolved = matched = 0
            for i in range(item["n"]):
                row = json.loads(next(f))
                r,c = validate(row,name,item["seed"]+i,role,bank)
                resolved += r
                matched += c
                key = (name,row["seed"])
                if key in records:
                    raise ValueError("Repeated native start")
                records.add(key)
                lookup = {v["tick"]:v for v in row["corrections"]}
                for shot in row["bolt_trace" if role==3 else "arrow_trace"]:
                    if shot["source"] != row["start"]["ref"] or shot["focus"] != row["target_start"]["ref"]:
                        raise ValueError("Unrelated physical shot")
                    src = lookup.get(shot["tick"])
                    if src is None:
                        counts["other_window"] += 1
                        continue
                    values = example(src,shot,aim_height)
                    if values is None:
                        counts["unusable"] += 1
                        continue
                    # No weapon telemetry, rollout identity or future motion in X.
                    rows.append([*src["inputs"],1.])
                    labels.append(values)
                    group = ("forced" if row["setup"]["imposed_footwork"] else
                             "anchored" if lane.startswith("perch-") else "free")
                    counts[group] += 1
                    groups.append(group)
            if (resolved,matched)!=(item["resolved"],item["matched"]):
                raise ValueError("Training coverage disagrees with native results")
        if next(f,None) is not None:
            raise ValueError("Unexpected additional starts")
    x,y = np.array(rows),np.array(labels)
    if x.shape != (len(groups),65) or not np.isfinite(x).all() or not np.isfinite(y).all():
        raise ValueError("Invalid or missing physical supervision")
    return x,y,np.asarray(groups),dict(counts)


def regress(x, y, weights, ridge, huber, steps=8):
    """Double-precision Huber regression, weighting the two axes separately."""
    if not (ridge>0 and huber>0 and np.all(weights>=0) and weights.sum()>0):
        raise ValueError("Invalid robust regression settings")
    regularizer = np.eye(x.shape[1])*ridge
    answers = []
    for target in y.T:
        robust = weights
        for _ in range(steps):
            xt = x.T * robust
            beta = np.linalg.solve(xt@x+regularizer, xt@target)
            error = np.abs(x@beta-target)
            robust = weights*(huber/np.maximum(huber,error))
        answers.append(beta)
    return np.array(answers)


def fit(x,y,group,args):
    w = np.where(group=="forced",args.forced,np.where(group=="anchored",args.anchored,1.))
    coeff = regress(x,y,w,args.ridge,args.huber)
    coeff *= np.array([[args.yaw],[args.pitch]])
    if (not np.isfinite(coeff).all() or abs(coeff).max()>64):
        raise ValueError("Unbounded release fit")
    pred = x@coeff.T
    scores = {}
    for key in sorted(set(group)):
        m = group==key
        scores[key] = dict(count=int(m.sum()),target_mae=np.abs(y[m]).mean(0).tolist(),
                           residual_mae=np.abs((pred-y)[m]).mean(0).tolist(),
                           rate_change_99=np.quantile(np.abs(pred[m]),.99,axis=0).tolist())
    return coeff, scores


def write(args, inputs, coeff):
    import torch
    from field_net import ROLES, export, make_model, read_into
    from fit import references
    torch.set_num_threads(2)
    if args.evidence.exists() or args.models.exists():
        raise FileExistsError("Choose new model and evidence paths")
    args.evidence.mkdir(parents=True)
    args.models.mkdir(parents=True)
    for role in ROLES:
        name = f"role-{role}.field"
        model = make_model()
        seed = read_into(model,role,args.source/name)
        if role == args.role:
            with torch.no_grad():
                model["release"].weight.add_(torch.tensor(coeff[:,:64],dtype=torch.float32))
                model["release"].bias.add_(torch.tensor(coeff[:,64],dtype=torch.float32))
        export(model,role,seed,args.models/name)
        torch.manual_seed(seed+428003)
        references(model,args.evidence/f"reference-{role}.json")
        actual = (args.models/name).read_bytes()
        old = inputs[name]
        start = 32+4*(BASE+OFFSETS["release"])
        width,height = EXTRA["release"]
        end = start+4*(width+1)*height
        if ((role != args.role and actual != old) or actual[:24] != old[:24] or
                actual[32:start] != old[32:start] or actual[end:] != old[end:]):
            raise ValueError("Release fit changed a protected weight")
    return describe(read(args.models))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ("source","data","evidence","models"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--role",type=int,choices=(1,3),required=True)
    ap.add_argument("--aim-height",type=float,default=1.,help="Label height above target feet in metres")
    for name,default in dict(ridge=.6,huber=.065,forced=0.,anchored=.7,yaw=.9,pitch=.9).items():
        ap.add_argument("--"+name,type=float,default=default)
    args = ap.parse_args()
    if not .35 <= args.aim_height <= 1.75:
        ap.error("Invalid training height")
    if not all(math.isfinite(v) and v>=0 for v in vars(args).values() if isinstance(v,float)):
        ap.error("Use finite nonnegative weights")
    inputs = read(args.source)
    src = describe(inputs)
    x,y,group,counts = samples(args.data,src,args.role,args.aim_height)
    coeff,scores = fit(x,y,group,args)
    out = write(args,inputs,coeff)
    record = dict(command=sys.argv,script=sha(Path(__file__)),source=src,models=out,role=args.role,
                  data=sha(args.data/"manifest.json"),coverage=counts,scores=scores,
                  coefficients=coeff.tolist())
    (args.evidence/"release.json").write_text(json.dumps(record,indent=2)+"\n",encoding="utf-8")
    print(args.role,out["roster"],counts,flush=True)
    for name,score in scores.items():
        print(name,score)


if __name__=="__main__":
    main()
