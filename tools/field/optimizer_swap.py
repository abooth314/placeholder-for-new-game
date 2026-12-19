"""Mechanism check after the paired run. Swap one trained module, holding all others fixed."""
import argparse
import copy
import json
from pathlib import Path

import torch
import fit
from field_net import ROLES, export, make_model, read_into
from optimizer_play import ARMS, verified


def transfer(model,donor,key):
    out=copy.deepcopy(model)
    if key!="control":
        out[key].load_state_dict(donor[key].state_dict())
    for name,m in out.items():
        expected=donor if name==key else model
        if any(not torch.equal(v,expected[name].state_dict()[k]) for k,v in m.state_dict().items()):
            raise ValueError("Unrelated module changed")
    return out


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ("training","source","models","evidence"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--seeds",nargs="+",type=int,required=True)
    ap.add_argument("--fraction",type=int,choices=(1,3,10,25,50,75,100),default=100)
    ap.add_argument("--modules",nargs="+",choices=list(fit.SCHEDULE),default=["fight","skill","track","plan"])
    opt=ap.parse_args()
    if len(set(opt.modules))!=len(opt.modules) or len(set(opt.seeds))!=len(opt.seeds):
        raise ValueError("Repeated seeds or modules")
    torch.set_num_threads(2)
    opt.models.mkdir(parents=True)
    opt.evidence.mkdir(parents=True)
    records=[]
    for seed in opt.seeds:
        base=opt.source/str(seed)
        proof=json.loads((opt.training/str(seed)/"completed.json").read_bytes())
        tag=lambda a:f"{a}-{opt.fraction}"
        banks={}
        for arm in ARMS:
            checkpoint=base/(tag(arm)+".field")
            verified(checkpoint,proof["files"][tag(arm)]["sha256"])
            banks[arm]=make_model()
            if read_into(banks[arm],1,checkpoint)!=seed:
                raise ValueError("Initial identity mismatch")
        for arm,peer in zip(ARMS,ARMS[::-1],strict=True):
            for mod in ["control",*opt.modules]:
                key=f"{seed}-{arm}-{mod}"
                dst=opt.models/key
                out=opt.evidence/key
                dst.mkdir()
                out.mkdir()
                model=transfer(banks[arm],banks[peer],mod)
                result=export(model,1,seed,dst/"role-1.field")
                if mod=="control" and result["sha256"]!=proof["files"][tag(arm)]["sha256"]:
                    raise ValueError("Identity round trip changed model bytes")
                for role in ROLES:
                    if role!=1:
                        f=f"role-{role}.field"
                        data=verified(base/f,proof["fillers"][str(role)]["sha256"])
                        with (dst/f).open("xb") as h:h.write(data)
                torch.manual_seed(428003)
                fit.references(model,out/"reference-1.json")
                records.append(dict(name=key,base=arm,seed=seed,other=peer,module=mod,
                                    source=proof["files"][tag(arm)]["sha256"],
                                    donor=proof["files"][tag(peer)]["sha256"],
                                    fraction=opt.fraction,sha256=result["sha256"]))
        print(seed,"controls and single-module transfers verified",flush=True)
    (opt.evidence/"manifest.json").write_text(json.dumps(records,indent=2)+"\n")


if __name__=="__main__":
    main()
