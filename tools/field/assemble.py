"""Export a new immutable roster from a native training panel, without replacing any bank."""
import argparse
import json
from pathlib import Path
import sys

import torch

from field_net import ROLES, NAMES, EXTRA, export, make_model, ordered_parameters, read_into, digest
from fit import references
from simulator import BASE, EXTRAS, sha


def main():
    p=argparse.ArgumentParser()
    for name in ("source","evolution","history","models","evidence"):
        p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--roles",nargs="+",type=int,choices=ROLES,default=list(ROLES))
    p.add_argument("--choose",nargs="*",default=[],help="Optional selection override, e.g. 1=2")
    opt=p.parse_args()
    torch.set_num_threads(2)
    if opt.models.exists() or opt.evidence.exists():
        raise FileExistsError("Roster and report require fresh destinations")
    overrides={int(r):int(i) for r,i in (token.split("=") for token in opt.choose)}
    manifest=json.loads((opt.history/"manifest.json").read_text())
    complete=json.loads((opt.history/"complete.json").read_text())
    if (complete["history"]!=sha(opt.history/"history.jsonl") or
            complete["manifest"]!=sha(opt.history/"manifest.json")):
        raise ValueError("Changed training record")
    finals={entry["role"]:entry for line in (opt.history/"history.jsonl").read_text().splitlines()
            if (entry:=json.loads(line))["stage"]=="panel"}
    expected={str(r):sha(opt.source/f"role-{r}.field") for r in ROLES}
    if manifest["models"]!=expected or manifest["split"]!="training only":
        raise ValueError("Mismatched native training source")
    choices={}
    changes={}
    receipts={}
    for r in opt.roles:
        result=opt.evolution/f"selection-{r}.json"
        if sha(result)!=complete["selections"][str(r)]:
            raise ValueError("Changed candidate record")
        panel=json.loads(result.read_text())
        index=overrides.get(r,panel["selected"])
        if panel["source_role"]!=r or not 0<=index<len(panel["candidates"]):
            raise ValueError("Invalid panel choice")
        choices[r]={"panel":sha(result),"chosen":index,"original":panel["selected"],"episodes":panel["episodes"]}
        for patch in panel["candidates"][index]:
            role=patch["role"]
            if role not in ROLES or role in changes:
                raise ValueError("Overlapping or unknown role")
            updates=dict(patch["replace"])
            if len(updates)!=len(patch["replace"]) or any(i<0 or i>=EXTRAS for i in updates):
                raise ValueError("Invalid readout index")
            changes[role]=updates
    if any(r not in choices for r in overrides):
        raise ValueError("Unknown selection override")
    opt.models.mkdir(parents=True)
    opt.evidence.mkdir(parents=True)
    for role in ROLES:
        file=f"role-{role}.field"
        model=make_model()
        seed=read_into(model,role,opt.source/file)
        with torch.no_grad():
            params=list(ordered_parameters(model))
            n=2*len(EXTRA)
            if sum(v.numel() for v in params[:-n])!=BASE or sum(v.numel() for v in params[-n:])!=EXTRAS:
                raise ValueError("Bad residual offset")
            readout=torch.cat([v.flatten() for v in params[-n:]])
            for i,value in changes.get(role,{}).items():
                readout[i]=value
            for v in params[-n:]:
                v.copy_(readout[:v.numel()].view_as(v))
                readout=readout[v.numel():]
        path=opt.models/file
        receipt=export(model,role,seed,path)
        restored=make_model()
        read_into(restored,role,path)
        if not all(torch.equal(a,b) for a,b in zip(model.parameters(),restored.parameters(),strict=True)):
            raise ValueError("Roundtrip failed")
        raw=path.read_bytes()
        if raw[32:32+BASE*4]!=(opt.source/file).read_bytes()[32:32+BASE*4]:
            raise RuntimeError("Source feature extractor changed")
        torch.manual_seed(seed+428003)
        references(restored,opt.evidence/f"reference-{role}.json")
        receipts[role]={**receipt,"residual_changes":len(changes.get(role,{})),"digest":str(digest(raw[32:]))}
        for row,choice in choices.items():
            candidate=finals[row]["candidate_banks"][choice["chosen"]]
            if str(role) in candidate and candidate[str(role)]!=receipts[role]["digest"]:
                raise RuntimeError(f"Exported role {role} disagrees with the native evaluation")
        print(role,NAMES[role],receipts[role]["residual_changes"],receipt["sha256"])
    record={"command":sys.argv,"source":expected,"panels":choices,"roster":receipts,
            "history":sha(opt.history/"history.jsonl"),"manifest":sha(opt.history/"manifest.json")}
    (opt.evidence/"roster.json").write_text(json.dumps(record,indent=2))


if __name__=="__main__":
    main()
