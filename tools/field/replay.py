"""Replay frozen native battles, verify their receipts and bundle a local tactics viewer."""
import argparse
import json
import math
import os
from pathlib import Path
import subprocess

from report import NAMES, PROBES, load_panel, sha

ACTIONS = ("Right bumper", "Left bumper", "Both bumpers", "Place rune", "Release rune",
           "Sneak", "Vanish", "Hold aim", "Secondary", "Reposition", "Primary", "Controls")
PLANS = ("Search", "Engage", "Travel")


def ground(point, radius, yaw=None):
    """Space::fermi_ground after normal projection, plus the facing derivative."""
    t,x,y,z=point
    c=math.hypot(1.,y)
    t,x,z=t/c,x/c,z/c
    scale=math.hypot(1.,x)
    pos=[round(radius*math.asinh(x),3),round(radius*math.asinh(z/scale),3)]
    if yaw is None:
        return pos
    # Space::frame transports the original north and east basis vectors.
    e,n=math.sin(yaw),math.cos(yaw)
    time=x*e+z*n
    east,north=e+time*x/(1+t),n+time*z/(1+t)
    u=east/scale
    v=(t*north-z*time)/(1+x*x)
    return pos,round(math.atan2(u,v),5)


def pack(task, row):
    radius=row["arena"]["radius"]
    roster=row["start"]
    # Do not expose 64-bit actor identifiers as JavaScript numbers.
    ref={p["ref"]:i for i,p in enumerate(roster)}
    if len(ref)!=len(roster) or not 0<radius<100000:
        raise ValueError("Invalid map or pilot identity")
    players=[[p["team"],p["role"],round(p["health"],2)] for p in roster]
    def member(key,pose,hp,yaw,hidden,*more):
        pos,bearing=ground(pose,radius,yaw)
        return [ref[key],*pos,round(hp,1),bearing,int(hidden),
                *(list(more[:3])+[ref.get(more[3],-1)] if more else [-1,-1,-1,-1])]
    initial=[member(p["ref"],p["position"],p["health"],p["yaw"],False) for p in roster]
    frames=[[0,initial,[],[[-1,-1],[-1,-1]] if task.startswith("contest") else [],[0,0]]]
    for f in row["timeline"]:
        if f["tick"]<=frames[-1][0] or f["tick"]>row["ticks"]:
            raise ValueError("Out-of-order frame")
        units=[member(*u) for u in f["units"]]
        if len({u[0] for u in units})!=len(units):
            raise ValueError("Duplicate unit")
        arrows=[[side,*ground(a,radius),*ground(b,radius)] for side,a,b in f["arrows"]]
        frames.append([f["tick"],units,arrows,f["posts"],f["scores"]])
    if len(frames)<2 or row["ticks"]-frames[-1][0]>2:
        raise ValueError("Missing terminal observation")
    hits=[[tick,ref.get(a,-1),ref[b],round(damage,1),dead]
          for tick,a,b,damage,dead in row["impacts"] if b in ref]
    if row["kind"]=="contest":
        a,b=row["scores"][:2]
    else:
        a,b=row["alive"]
        if a and b:
            a=b=0
    return {"task":task,"seed":row["seed"],"digest":row["world_digest"],"arena":row["arena"],
            "ticks":row["ticks"],"players":players,"frames":frames,"hits":hits,
            "result":"Win" if a>b else "Loss" if b>a else "Draw",
            "alive":row["alive"],"score":row.get("scores"),"cadence":row.get("cadence",{})}


def validate_run(source, replay):
    for key in ("seed","role","start","bank","banks","world_digest","ticks","plans","participants",
                "information","hp","damage","kills","passed","alive","events","scores","pvp_stealth",
                "cadence","requested","accepted","missed","updates","continuity","probe_requests","signals"):
        if replay.get(key)!=source.get(key):
            raise ValueError(f"Replay mismatch for {key} at seed {source['seed']}")


def render(output, data):
    template=Path(__file__).with_name("replay.html").read_text(encoding="utf-8")
    token="/*REPLAY*/null"
    if template.count(token)!=1 or not data["games"]:
        raise ValueError("Invalid viewer or empty selection")
    content={"roles":NAMES,"probes":PROBES,"plans":PLANS,"actions":ACTIONS,**data}
    raw=json.dumps(content,ensure_ascii=True,allow_nan=False,separators=(",",":")).replace("<",r"\u003c")
    with output.open("x",encoding="utf-8") as stream:
        stream.write(template.replace(token,raw))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("panel",type=Path)
    ap.add_argument("--models",type=Path,required=True)
    ap.add_argument("--exe",type=Path,required=True)
    ap.add_argument("--output",type=Path,required=True)
    ap.add_argument("--case",nargs=2,action="append",required=True,metavar=("TASK","ZERO_BASED_INDEX"))
    opt=ap.parse_args()
    if opt.output.exists():
        raise FileExistsError(opt.output)
    manifest,panel=load_panel(opt.panel,opt.models)
    if sha(opt.exe)!=manifest["executable"]:
        raise ValueError("Re-run with the executable used for this panel")
    requests=[]
    needed={}
    for task,num in opt.case:
        if not task.startswith(("squad","contest")) or "-spar" in task or task not in panel or not num.isdigit():
            raise ValueError("Choose a recorded squad or contest against Lua")
        i=int(num)
        if i>=len(panel[task]):
            raise ValueError(f"No episode {num} for {task}")
        requests.append((task,i))
        needed.setdefault(task,set()).add(i)
    games={}
    for task,indices in needed.items():
        if (opt.panel.parent/"STOP_NEW_JOBS").exists():
            raise InterruptedError("STOP_NEW_JOBS")
        if os.name=="nt":
            cmd="(Get-Process -Name 'curved*','field_*' -ErrorAction SilentlyContinue | Measure-Object).Count"
            if int(subprocess.check_output(["powershell.exe","-NoProfile","-Command",cmd],text=True,
                                          creationflags=subprocess.CREATE_NO_WINDOW))>=2:
                raise RuntimeError("No native experiment slot")
        # Restore the same world epochs and 64-bit references even for a
        # later example. Replay its exact process prefix just once per task.
        seed=panel[task][0]["seed"]
        count=max(indices)+1
        args=[opt.exe.resolve(),Path.cwd(),opt.models.resolve(),task+"-film","all",
              str(seed&0x3fffffff),str(count),str(seed>>30)]
        with subprocess.Popen(args,stdout=subprocess.PIPE,
                              creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0)) as runner:
            for index in range(count):
                line=runner.stdout.readline()
                if not line:
                    raise RuntimeError(f"Replay ended before {task} {index}")
                row=json.loads(line)
                validate_run(panel[task][index],row)
                if index in indices:
                    games[(task,index)]=pack(task,row)
                    print(task,index,"reproduced",row["world_digest"],len(row["timeline"]),"frames",flush=True)
            if runner.stdout.readline() or runner.wait():
                raise RuntimeError(f"Unexpected replay result for {task}")
    render(opt.output,dict(games=[games[key] for key in requests],partition=manifest["partition"],
                           summary=sha(opt.panel/"summary.json"),executable=manifest["executable"]))


if __name__=="__main__":
    main()
