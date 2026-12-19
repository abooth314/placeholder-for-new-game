"""Replay a frozen module swap on identical native starts. One subprocess at a time."""
import argparse
from collections import Counter
import gzip
import json
import os
from pathlib import Path
import subprocess
import statistics

from optimizer_play import sha, verified, summarize
from receipts import coverage


def details(rows):
    shots=[r["launches"] for r in rows]
    first=[line[0]["tick"] for line in shots if line]
    gaps=Counter(y["tick"]-x["tick"] for line in shots for x,y in zip(line,line[1:]))
    return dict(**summarize(rows),first=first,median_first=statistics.median(first) if first else None,
                gaps=gaps,focused=sum(x["aimed"] for x in rows),visible=sum(x["visibility"] for x in rows))


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ("models","source","evidence","exe"):
        ap.add_argument("--"+name,type=Path,required=True)
    ap.add_argument("--count",type=int,default=8)
    opt=ap.parse_args()
    records=json.loads((opt.source/"manifest.json").read_bytes())
    if not 1<=opt.count<=64:
        raise ValueError("Unexpected number of cases")
    opt.evidence.mkdir(parents=True)
    starts={}
    results={}
    def run(cmd):
        if (opt.evidence.parent/"STOP_NEW_JOBS").exists():
            raise InterruptedError("STOP_NEW_JOBS")
        return subprocess.run(cmd,capture_output=True,creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
    for r in records:
        name=r["name"]
        if name in results:raise ValueError("Repeated comparison")
        base=opt.models/name
        cmd=[opt.exe.resolve(),Path.cwd(),base.resolve()]
        raw=verified(base/"role-1.field",r["sha256"])
        bank=str(int.from_bytes(raw[24:32],"little"))
        ref=run([*cmd,"verify","1","1","1","0",opt.source/name])
        if ref.returncode and b"parity failed" not in ref.stderr:
            ref.check_returncode()
        check=json.loads(ref.stdout)
        if check["bank"]!=bank:raise ValueError("Parity bank mismatch")
        item=dict(bank=bank,parity=check,verified=not ref.returncode)
        # The same two lanes and starts as in the paired selection panel.
        with gzip.open(opt.evidence/(name+".jsonl.gz"),"wb",compresslevel=3) as log:
            for task,base_seed in (("marks-strafe",20971289),("marks-perch-level",21271289)):
                episode=[*cmd,task,"1",str(base_seed)]
                result=run([*episode,str(opt.count),"1","--case-threads=4"])
                result.check_returncode()
                rows=[json.loads(line) for line in result.stdout.splitlines()]
                start=coverage(task,rows,[1],base_seed,opt.count,1)
                if not start or starts.setdefault(task,start)!=start:
                    raise ValueError("Different starting poses")
                if any(x["updates"] or x["teacher"] or x["missed"] or not x["continuity"] or
                       x["bank"]!=bank or x["initialization_seed"]!=r["seed"] or x["information"]["unbound"] for x in rows):
                    raise ValueError("Unqualified physical round")
                item[task]=details(rows)
                log.write(result.stdout)
                trace=run([*episode,"1","1","trace"])
                trace.check_returncode()
                witness=json.loads(trace.stdout)
                if any(witness[k]!=rows[0][k] for k in ("seed","score","world_digest","bank","launches")):
                    raise ValueError("Tracing changed behavior")
                log.write(trace.stdout)
        item["sha256"]=sha((opt.evidence/(name+".jsonl.gz")).read_bytes())
        results[name]=item
        print(name,*(item[t]["median_first"] for t in ("marks-strafe","marks-perch-level")),flush=True)
    with (opt.evidence/"results.json").open("x") as f:
        json.dump(dict(exe=sha(opt.exe.read_bytes()),starts=starts,results=results),f,indent=1,allow_nan=False)


if __name__=="__main__":
    main()
