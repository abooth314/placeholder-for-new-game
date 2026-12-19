"""Audit a paired battleground run and export an offline score and shooting report."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path

import battlegrounds
from bundle import describe, read


def check_pairs(cases):
    if not cases:
        raise ValueError("No battles")
    first=cases[0]
    mode=first.get("mode","coppermere")
    if mode not in ("coppermere","gulch"):
        raise ValueError("Unrecognized battleground")
    groups=defaultdict(list)
    for c in cases:
        if (c.get("mode","coppermere")!=mode or c["seconds"]!=first["seconds"] or
                c["detail"]!=first["detail"] or not 0<=c["lineup"]<=0xffffffff):
            raise ValueError("Mixed battle settings")
        groups[c["models"],c["lineup"]].append(c["side"])
    if any(sorted(sides)!=["blue","red"] for sides in groups.values()):
        raise ValueError("Expected both colors exactly once for each opening")
    if len(groups)!=len({k for k,_ in groups})*len({s for _,s in groups}):
        raise ValueError("Unequal opening coverage")
    return mode


def build(root,folder):
    meta=json.loads((root/"manifest.json").read_bytes())
    receipts=json.loads((root/"results.json").read_bytes())
    cases=meta["cases"]
    mode=check_pairs(cases)
    info=describe(read(folder))
    matching=[name for name,model in meta["rosters"].items() if model==info]
    if len(matching)!=1:
        raise ValueError("Selected roster is absent or ambiguous")
    selected={i for i,c in enumerate(cases) if c["models"]==matching[0]}
    if not selected:
        raise ValueError("No matches for this roster")
    times=defaultdict(list)
    last={}
    first="takes" if mode=="gulch" else "captures"
    hasher=hashlib.sha256()
    def source():
        with (root/"matches.jsonl").open("rb") as f:
            for line in f:
                hasher.update(line)
                yield line
                r=json.loads(line)
                i=r["case"]
                if i not in selected:continue
                if not r["tick"]:
                    times[i].append([0]*7)
                    continue
                team=int(cases[i]["side"]=="red")
                order=lambda k:r[k][::1-2*team]
                times[i].append([r["tick"],*order("scores"),*order("kills"),*order(first)])
                if r["final"]:last[i]=r
    actual=battlegrounds.audit(source(),cases,meta["rosters"])
    if hasher.hexdigest()!=receipts["receipts_sha256"] or actual!=receipts["results"]:
        raise ValueError("Changed native evidence or score summary")
    rows=[]
    for result in actual:
        i=result["case"]
        if i not in selected:continue
        r=last[i]
        team=int(r["side"]=="red")
        if not r.get("flights"):
            raise ValueError("Missing flight evidence")
        ask=r["consult"]
        if (not 0<=ask["redirected"]<=ask["pairs"] or not 0<=ask["replanned"]<=ask["pairs"]
                or not 0<=ask["delivered"]<=ask["accepted"]):
            raise ValueError("Inconsistent request accounting")
        bands=[]
        for side in (team,1-team):
            counts=[dict(launched=0,resolved=0,hit=0,on_focus=0,shield=0,moving=0,moving_hit=0) for _ in range(6)]
            for group,shots in r["flights"][side].items():
                if group!="core:archer/arrow":continue
                for k,v in enumerate(shots):
                    for key in counts[k]:counts[k][key]+=v[key]
            bands.append(counts)
        rows.append(dict(**result,trace=times[i],consult=ask,arrows=bands))
    return dict(name="Timberline" if mode=="gulch" else "Coppermere",size=10 if mode=="gulch" else 15,
                roster=info["roster"],exe=meta["executable_sha256"],digest=hasher.hexdigest(),
                limit=cases[0]["seconds"],games=rows)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("batch",type=Path)
    ap.add_argument("--models",type=Path,required=True)
    ap.add_argument("--output",type=Path,required=True)
    opt=ap.parse_args()
    report=build(opt.batch,opt.models)
    template=Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
    template=template.replace("__STYLE__",Path(__file__).with_name("field_lab.css").read_text(encoding="utf-8"))
    data=json.dumps(report,separators=(",",":"),allow_nan=False).replace("<","\\u003c")
    with opt.output.open("x",encoding="utf-8") as out:out.write(template.replace("__STUDY__",data))
    print(report["name"],report["roster"],len(report["games"]),"paired-side games verified")


if __name__=="__main__":
    main()
