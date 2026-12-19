"""Train a fresh Field archer twice on exactly the same ordered tensors.

Each step draws one new minibatch. Both independent graphs consume these
same two tensors before the next draw. No model is loaded from an experiment
or from playtest. Per-module checkpoints are joined at matched fractions.
"""
import argparse
import copy
import hashlib
import json
import math
from pathlib import Path
import sys
import time

import torch

import fit
from field_net import ROLES, make_model, export, read_into, ordered_parameters
from gradient_filter import Grokfast

ARMS=("regular","grokfast")
FRACTIONS=(0,1,3,10,25,50,75,100)
ROLE=1
LANES=("foundation","contacts-broad","marks-strafe","marks-sprint","marks-perch-mid",
       "marks-perch-level","marks-drift-post","marks-evade")


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def tensor_id(tensors):
    h=hashlib.sha256()
    for t in tensors:
        h.update(str((tuple(t.shape),str(t.dtype))).encode("ascii"))
        h.update(t.detach().cpu().contiguous().numpy().tobytes())
    return h.hexdigest()


def save(path,info):
    with path.open("x",encoding="utf-8") as f:
        json.dump(info,f,allow_nan=False,indent=1)


def paired_models(seed):
    torch.manual_seed(seed)
    master=make_model()
    arms={arm:copy.deepcopy(master) for arm in ARMS}
    for p,a,b in zip(ordered_parameters(master),*(ordered_parameters(m) for m in arms.values()),strict=True):
        if not torch.equal(a,p) or not torch.equal(b,p) or len({p.data_ptr(),a.data_ptr(),b.data_ptr()})!=3:
            raise RuntimeError("Non-identical initial values or shared mutable weights")
    return master,arms


class Update:
    def __init__(self,net,name,lr,cuda,filtered,decay,gain):
        self.net=net
        self.name=name
        self.parameters=tuple(net.parameters())
        self.opt=torch.optim.AdamW(self.parameters,lr=lr,weight_decay=.0005,fused=cuda,capturable=cuda)
        self.ema=Grokfast(self.parameters,decay,gain) if filtered else None
        if self.opt.state:
            raise RuntimeError("Optimizer was not freshly initialized")

    def update(self,x,y):
        self.opt.zero_grad(set_to_none=True)
        loss=fit.objective(self.name,self.net(x),y)
        loss.backward()
        if self.ema is not None:
            self.ema.apply()
        torch.nn.utils.clip_grad_norm_(self.parameters,1.0,error_if_nonfinite=False)
        self.opt.step()
        return loss.detach()

    def count(self):
        return {int(self.opt.state[p]["step"].item()) for p in self.parameters}


def milestones(steps):
    if steps<500:
        raise ValueError("Need at least five updates at the first checkpoint")
    return {round(steps*percent/100):percent for percent in FRACTIONS}


def fit_pair(opt,models,name,steps,store,reverse,*,skill_practice="original"):
    torch.manual_seed(opt.data_seed+104729*(list(fit.SCHEDULE).index(name)+1))
    generator=fit.make_lesson(name,bow_practice=opt.bow,skill_practice=skill_practice)
    history=name=="history"
    size=192 if history else opt.batch
    cuda=opt.device.type=="cuda"
    rate=.005 if history else .006
    lr=torch.tensor(rate,device=opt.device) if cuda else rate
    evaluation=generator(768 if history else 16384,ROLE,opt.device)
    def draw():
        return generator(size,ROLE,opt.device)
    arms={a:Update(m[name],name,lr,cuda,a=="grokfast",opt.decay,opt.gain) for a,m in models.items()}
    checks={}
    schedule=milestones(steps)
    order=ARMS[::-1] if reverse else ARMS
    receipts={"steps":steps,"batch":size,"rate":rate,"heldout":tensor_id(evaluation),
              "initial":tensor_id(arms["regular"].parameters),"checks":checks}
    if receipts["initial"]!=tensor_id(arms["grokfast"].parameters):
        raise ValueError("Paired starting weights diverged")
    elapsed={a:[] for a in ARMS}
    def check(step,xy=None):
        stamp=schedule[step]
        record={"step":step}
        if xy is not None:
            record["batch_sha256"]=tensor_id(xy)
        for a,arm in arms.items():
            if step and arm.count()!={step}:
                raise ValueError("AdamW clocks diverged")
            if step and not torch.isfinite(last[a]):
                raise FloatingPointError("Nonfinite training loss")
            store[a,stamp][name].load_state_dict(arm.net.state_dict())
            record[a]=fit.evaluate(arm.net,name,evaluation)
            record[a]["parameters"]=tensor_id(arm.parameters)
        checks[stamp]=record
        if step==0 and record[ARMS[0]]!=record[ARMS[1]]:
            raise ValueError("Step-zero evaluations differ")
    check(0)
    t0=time.perf_counter()
    last={}
    if cuda:
        # The first four AdamW updates are actual shared warmup minibatches,
        # as in fit.py. Graph capture records work without executing a step.
        stream=torch.cuda.Stream()
        stream.wait_stream(torch.cuda.current_stream())
        with torch.cuda.stream(stream):
            for step in range(1,5):
                xy=draw()
                for a in order:
                    last[a]=arms[a].update(*xy)
        torch.cuda.current_stream().wait_stream(stream)
        data_graph=torch.cuda.CUDAGraph()
        with torch.cuda.graph(data_graph):
            shared=draw()
        graphs={a:torch.cuda.CUDAGraph() for a in ARMS}
        for a in order:
            with torch.cuda.graph(graphs[a]):
                last[a]=arms[a].update(*shared)
        if any(arm.count()!={4} for arm in arms.values()):
            raise RuntimeError("Graph capture changed optimizer state")
    for step in range(5 if cuda else 1,steps+1):
        r=rate*(.025+.975*(.5+.5*math.cos(math.pi*step/steps))) if step>4 else rate
        # Alternate first use to avoid giving just one arm a warm cache.
        sequence=order if step%2 else order[::-1]
        timed=step%31==0
        if cuda:
            lr.fill_(r)
            data_graph.replay()
            xy=shared
        else:
            xy=draw()
        for a in sequence:
            if cuda:
                if timed:
                    begin,end=torch.cuda.Event(enable_timing=True),torch.cuda.Event(enable_timing=True)
                    begin.record()
                graphs[a].replay()
                if timed:
                    end.record()
                    elapsed[a].append((begin,end))
            else:
                arms[a].opt.param_groups[0]["lr"]=r
                start=time.perf_counter()
                last[a]=arms[a].update(*xy)
                if timed:elapsed[a].append(1000*(time.perf_counter()-start))
        if step in schedule:
            check(step,xy)
    if cuda:
        torch.cuda.synchronize()
    receipts["update_ms"]={a:([b.elapsed_time(e) for b,e in rows] if cuda else rows)
                           for a,rows in elapsed.items()}
    receipts["paired_seconds"]=time.perf_counter()-t0
    return receipts


def train(opt,seed,index):
    path=opt.models/str(seed)
    out=opt.evidence/str(seed)
    path.mkdir()
    out.mkdir()
    master,models=paired_models(seed)
    store={(arm,stamp):copy.deepcopy(master) for arm in ARMS for stamp in FRACTIONS}
    initial=export(master,ROLE,seed,path/"initial.field")
    for m in models.values():
        m.to(opt.device)
    started=time.perf_counter()
    lesson_digests={}
    for i,name in enumerate(opt.modules):
        if (opt.evidence.parent/"STOP_NEW_JOBS").exists():
            raise InterruptedError("STOP_NEW_JOBS")
        n=max(500,round(fit.SCHEDULE[name]*opt.scale))
        record=fit_pair(opt,models,name,n,store,(index+i)%2)
        save(out/(name+".json"),record)
        lesson_digests[name]=[record["heldout"]]+[x.get("batch_sha256") for x in record["checks"].values()]
        print(seed,name,n,*(round(record["checks"][100][a]["loss"],7) for a in ARMS),
              "paired seconds",round(record["paired_seconds"],2),flush=True)
    # The native learner always expects six banks. Only the archer will be
    # spawned for inference. Five untrained peers stay identical in all arms.
    fillers={}
    for role in ROLES:
        if role==ROLE:continue
        s=seed+1009*(role-ROLE)
        torch.manual_seed(s)
        fillers[role]=export(make_model(),role,s,path/f"role-{role}.field")
    files={}
    for (a,stamp),model in store.items():
        tag=f"{a}-{stamp}"
        file=path/(tag+".field")
        item=export(model,ROLE,seed,file)
        verify=make_model()
        read_into(verify,ROLE,file)
        if any(not torch.equal(x,y) for x,y in zip(ordered_parameters(model),ordered_parameters(verify),strict=True)):
            raise ValueError("Export changed the model")
        if not stamp and item!=initial:
            raise ValueError("Byte-for-byte initial checkpoint equality failed")
        torch.manual_seed(428003)
        ref=out/tag
        ref.mkdir()
        fit.references(verify,ref/"reference-1.json")
        item["reference"]=sha(ref/"reference-1.json")
        files[tag]=item
    if files["regular-0"]!=files["grokfast-0"]:
        raise ValueError("Initial reference mismatch")
    result={"seed":seed,"initial":initial,"files":files,"fillers":fillers,
            "lesson_digests":lesson_digests,"elapsed":time.perf_counter()-started}
    save(out/"completed.json",result)
    print(seed,"all snapshots verified",initial["sha256"],flush=True)
    return lesson_digests


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--seeds",nargs="+",type=int,required=True)
    ap.add_argument("--data-seed",type=int,default=5911712)
    ap.add_argument("--models",type=Path,required=True)
    ap.add_argument("--evidence",type=Path,required=True)
    ap.add_argument("--lab",type=Path,help="Pin the native executable and write the game protocol before fitting")
    ap.add_argument("--base-seed",type=int,default=20771289)
    ap.add_argument("--starts",type=int,default=16)
    ap.add_argument("--device",type=torch.device,default="cuda")
    ap.add_argument("--batch",type=int,default=2048)
    ap.add_argument("--modules",nargs="+",choices=list(fit.SCHEDULE),default=list(fit.SCHEDULE))
    ap.add_argument("--scale",type=float,default=1.)
    ap.add_argument("--decay",type=float,default=.98)
    ap.add_argument("--gain",type=float,default=2.)
    ap.add_argument("--bow",choices=("steady","volley","original"),default="steady")
    opt=ap.parse_args()
    if (len(set(opt.seeds))!=len(opt.seeds) or min(opt.seeds)<2000 or max(opt.seeds)>2**31-10000 or
            opt.batch<32 or len(set(opt.modules))!=len(opt.modules) or not 0<opt.scale<=10 or
            not 0<=opt.decay<1 or not 0<opt.gain<=100 or opt.device.type not in ("cpu","cuda")):
        ap.error("Invalid paired optimizer design")
    torch.set_num_threads(2)
    torch.set_float32_matmul_precision("highest")
    torch.use_deterministic_algorithms(True)
    if opt.lab and (not opt.lab.is_file() or not 1<=opt.starts<=500 or
                    not 0<=opt.base_seed<999000000 or set(opt.modules)!=set(fit.SCHEDULE)):
        ap.error("The game protocol requires a native lab, a valid start range and the full module list")
    opt.evidence.mkdir(parents=True)
    opt.models.mkdir(parents=True)
    if opt.lab:
        save(opt.evidence/"protocol.json",dict(seeds=opt.seeds,arms=ARMS,fractions=FRACTIONS,
             starts=opt.starts,base_seed=opt.base_seed,split=1,lanes=LANES,exe=sha(opt.lab),
             primary="Paired difference in physical projectile hits per round at full budget",
             qualification="Retain every round. Report insufficient lateral travel and numerical flags."))
    sources={f.name:sha(f) for f in Path(__file__).parent.glob("*.py")}
    save(opt.evidence/"plan.json",{"seeds":opt.seeds,"arms":ARMS,"fractions":FRACTIONS,"command":sys.argv,
         "modules":{k:max(500,round(fit.SCHEDULE[k]*opt.scale)) for k in opt.modules},
         "batch":opt.batch,"history_batch":192,"data_seed":opt.data_seed,"lessons":opt.bow,
         "role":ROLE,"torch":str(torch.__version__),"sources":sources,
         "device":torch.cuda.get_device_name() if opt.device.type=="cuda" else "CPU",
         "adamw":{"weight_decay":.0005,"norm_limit":1.,"lr":.006,"history_lr":.005},
         "ema":{"first":"gradient","before_clipping":True,"decay":opt.decay,"gain":opt.gain}})
    first=None
    for i,seed in enumerate(opt.seeds):
        result=train(opt,seed,i)
        if first is not None and result!=first:
            raise ValueError("Lesson stream validation differs across initialization seeds")
        first=result
    save(opt.evidence/"complete.json",{"seeds":opt.seeds})


if __name__=="__main__":
    main()
