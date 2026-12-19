"""Test a single early/late module swap within each optimizer and seed."""
import argparse
import gzip
import json
from collections import Counter
from pathlib import Path

import torch
from field_net import export, make_model, read_into
from optimizer_duels import behavior, evaluate, replay, summarize
from optimizer_play import sha, verified
from optimizer_report import expect
from optimizer_swap import transfer


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ("models","training","report","duels","stage","exe","evidence"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--module",choices=("fight","skill","rank","track","plan"),required=True)
    opt=ap.parse_args()
    torch.set_num_threads(1)
    study=json.loads(opt.report.read_bytes())
    baseline=replay(opt.duels,study)
    control=baseline["plan"]
    files={q.name:sha(q.read_bytes()) for q in Path("assets/core/bots").glob("*.lua")}
    expect(control["exe"]==sha(opt.exe.read_bytes()) and control["bots"]==files,
           "Require the same binary and Lua opponents")
    opt.threads=control["threads"]
    plan={**control,"swap":opt.module,"donor":{"25":100,"100":25},
          "reference":sha((opt.duels/"results.json").read_bytes())}
    opt.stage.mkdir()
    opt.evidence.mkdir()
    (opt.evidence/"plan.json").write_text(json.dumps(plan,indent=2))

    def mix(folder,run,arm,percent,work):
        def get(p):
            item=run["checks"][f"{arm}-{p}"]
            f=folder/f"{arm}-{p}.field"
            verified(f,item["sha256"])
            model=make_model()
            expect(read_into(model,1,f)==run["seed"],"Identity mismatch")
            return model
        combined=transfer(get(percent),get(plan["donor"][str(percent)]),opt.module)
        path=work/f"{arm}-{percent}-mixed.field"
        meta=export(combined,1,run["seed"],path)
        raw=verified(path,meta["sha256"])
        check=make_model()
        expect(read_into(check,1,path)==run["seed"] and
               all(torch.equal(u,v) for u,v in zip(check.parameters(),combined.parameters(),strict=True)),
               "Changed reloaded module")
        return raw,dict(sha256=meta["sha256"],bank=str(int.from_bytes(raw[24:32],"little")),
                        verified=None)

    rows,starts=evaluate(opt,study,plan,mix)
    expect(baseline["starts"]==starts and control["bots"]=={q.name:sha(q.read_bytes())
           for q in Path("assets/core/bots").glob("*.lua")} and control["exe"]==sha(opt.exe.read_bytes()),
           "Changed poses, scripts or binary")
    pairs=[]
    for original,trial in zip(baseline["records"],rows,strict=True):
        identity={k:original[k] for k in ("arm","seed","percent")}
        expect(all(trial[k]==v for k,v in identity.items()),"Different intervention order")
        def read(directory,entry):
            raw=verified(directory/entry["filename"],entry["sha256"])
            counts=Counter()
            for line in gzip.decompress(raw).splitlines():
                row=json.loads(line)
                counts.update(behavior(row))
                counts.update(wins=int(row["passed"]),damage=row["damage"][0],
                              hits=int(row["damage"][0]>0),fights=1)
            return dict(counts)
        pairs.append(dict(**identity,base=read(opt.duels,original),trial=read(opt.evidence,trial)))
    results=dict(plan=plan,starts=starts,records=rows,stats=summarize(rows,plan),pairs=pairs)
    with (opt.evidence/"results.json").open("x",encoding="utf-8") as out:
        json.dump(results,out,indent=2,allow_nan=False)


if __name__=="__main__":
    main()
