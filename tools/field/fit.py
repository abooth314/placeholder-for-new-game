"""Fit one new set of independent class banks, or refit selected modules."""
import argparse
import copy
import json
import math
from pathlib import Path
import time
import hashlib
import sys

import torch
from torch.nn import functional as F
import lessons
import losses
import tactics
import skill_lessons
import attention_lessons
from field_net import module, EXTRA_HEADS
from gradient_filter import Grokfast
from field_net import ROLES, NAMES, SHAPES, EXTRA, make_model, export, read_into

# Each optimization step samples a fresh batch, including during CUDA graph replay.
SCHEDULE = {"rank": 6500, "track": 6800, "plan": 3600, "travel": 6800,
            "fight": 10500, "scan": 1900, "probe": 2500, "history": 1050, "skill": 8800,
            "survey": 2400, "relay": 1600, "departure": 2400, "dispatch": 4200,
            "consult": 1800, "balance": 3400, "detour": 3800, "footing": 3700, "recovery": 3100,
            "patrol": 4000}
# Preserve the matched optimizer experiment and random streams for the
# original modules. Attention is an explicit follow-up from a frozen roster.
ALL_MODULES = {**SCHEDULE, "attention":6500, "retention":3800, "bearing":4500,
               "support":4800, "incantation":900}


def objective(name, p, y):
    if name=="bearing":
        return losses.categorical(p,y).mean()+.0003*F.relu(p.abs()-13.).square().mean()
    if name=="incantation":
        return F.smooth_l1_loss(p,y,beta=.025)
    if name=="support":
        # Gate and steering errors both matter. Unjustified motion costs
        # more than sliding slightly too little towards an approaching ally.
        err=F.smooth_l1_loss(p,y,beta=.12,reduction="none")
        return (err[:,0]+2.*err[:,1:].mean(1)*(1.+(y[:,0]<0))).mean()
    if name=="attention":
        error=F.smooth_l1_loss(p,y,beta=.12,reduction="none")
        return (error[:,:2].mean()+1.4*error[:,2:4].mean()+error[:,4:6].mean()+
                error[:,6:8].mean()+.45*error[:,8:].mean())
    if name=="retention":
        return F.smooth_l1_loss(p,y,beta=.15)
    if name in ("scan", "plan", "probe"):
        return losses.categorical(p, y).mean()
    if name=="skill":
        target=y[:,:11]
        benefit=F.smooth_l1_loss(p[:,:11],target,beta=.25,reduction="none")
        steer=F.smooth_l1_loss(p[:,11:],y[:,11:],beta=.04,reduction="none")
        move=steer[:,2:].mean(-1)*(1.+5.*(target[:,9]>0))
        return (benefit*(1.+2*(target>0))).sum(-1).mean()+2*steer[:,:2].mean()+move.mean()
    if name in ("fight", "travel"):
        k = 2 if name == "fight" else 4
        analog = F.smooth_l1_loss(p[:, :k], y[:, :k], beta=.16)
        # A per-decision loss. Every binary decision retains its negative samples.
        logits = p[:, k:]
        labels = y[:, k:]
        binary = losses.binary(logits, labels.bool())
        # Easy negatives can push the logits arbitrarily far from zero,
        # amplifying FP32 reduction differences without changing the button.
        excess = F.relu(logits.abs() - 20.).square().mean()
        return 2*analog + (binary * (1.+2.*labels)).sum(-1).mean() + .0003 * excess
    if name == "track":
        # Extra resolution close to firing. Limit the influence of a turn
        # across the angular wrap at the rear of the shooter.
        w = 1 + 6*(y.abs()<.55)
        return (w * F.smooth_l1_loss(p, y, beta=.04, reduction="none")).mean()
    if name == "rank":
        return F.smooth_l1_loss(p, y, beta=.25)
    return F.mse_loss(p,y)


@torch.no_grad()
def evaluate(net, name, xy):
    x, y = xy
    pred = net(x)
    if not torch.isfinite(pred).all():
        raise FloatingPointError("Invalid policy output")
    info = {"loss": objective(name,pred,y).item()}
    if name in ("scan", "plan", "probe", "bearing"):
        info["accuracy"] = (pred.argmax(-1)==y).float().mean().item()
        info["class_counts"] = y.bincount(minlength=pred.size(-1)).tolist()
    elif name in ("travel", "fight"):
        k = 2 if name == "fight" else 4
        if not torch.all((y[:,k:] == 0) | (y[:,k:] == 1)):
            raise ValueError("Nonbinary labels need an explicit soft teacher")
        truth = y[:, k:]>0
        called = pred[:, k:]>0
        info["controls_mae"] = (pred[:,:k]-y[:,:k]).abs().mean(0).tolist()
        info["logit_max_abs"] = pred[:,k:].abs().max().item()
        info["controls_above"] = (y[:,:k]>.01).sum(0).tolist()
        info["controls_below"] = (y[:,:k]<-.01).sum(0).tolist()
        info["synthetic_positives"] = truth.sum(0).tolist()
        info["tp"] = (truth & called).sum(0).tolist()
        info["fp"] = (~truth & called).sum(0).tolist()
        info["fn"] = (truth & ~called).sum(0).tolist()
        info["all_buttons_correct"] = (truth==called).all(-1).float().mean().item()
    elif name == "skill":
        expected,called=y[:,:11]>0,pred[:,:11]>0
        info["synthetic_positives"]=expected.sum(0).tolist()
        info["tp"]=(expected & called).sum(0).tolist()
        info["fp"]=(~expected & called).sum(0).tolist()
        info["fn"]=(expected & ~called).sum(0).tolist()
        info["controls_mae"]=(y[:,11:]-pred[:,11:]).abs().mean(0).tolist()
        choice=lambda v: torch.cat([v[:,:11],torch.zeros_like(v[:,0:1])],1).argmax(1)
        info["choice_accuracy"]=(choice(y)==choice(pred)).float().mean().item()
    elif name == "track":
        delta = ((pred.tanh()-y.tanh())*lessons.TURN).abs()
        info["rate_mae"] = delta.mean(0).tolist()
        info["rate_near_mae"] = delta[y.abs().amax(-1)<.25].mean(0).tolist()
        info["rate_p95"] = delta.quantile(.95,dim=0).tolist()
    elif name == "history":
        info["last_mae"] = (pred[-1]-y[-1]).abs().mean(0).tolist()
        info["cue_accuracy"] = (pred[-1,:,0].round()==y[-1,:,0].round()).float().mean().item()
        info["periods"] = (2+30*net.theta.sigmoid()).tolist()
    elif name=="departure":
        info["mae"]=(pred-y).abs().mean(0).tolist()
        info["p95"]=(pred-y).abs().quantile(.95,dim=0).tolist()
        decisions=[0,1,6,7]
        info["positive"]=(y[:,decisions]>0).sum(0).tolist()
        info["negative"]=(y[:,decisions]<0).sum(0).tolist()
        info["accuracy"]=((pred[:,decisions]>0)==(y[:,decisions]>0)).float().mean(0).tolist()
    elif name in ("dispatch","balance","consult","detour","footing","recovery","patrol"):
        scale=pred.new_tensor({"dispatch":[12,8,16,8],"balance":[12,8,16,16],"consult":[1],
                               "detour":[1,1,12,12,12,12,12,1],"footing":[1,1,1,1,12,12,12,12,12],
                               "recovery":[20,8],"patrol":[32,12,1]}[name])
        delta=(pred-y).abs()*scale
        info["mae_logits"]=delta.mean(0).tolist()
        info["p95"]=delta.quantile(.95,dim=0).tolist()
        info["positive"]=(y>0).sum(0).tolist()
        info["negative"]=(y<0).sum(0).tolist()
        info["accuracy"]=((pred>0)==(y>0)).float().mean(0).tolist()
    elif name=="relay":
        scale=pred.new_tensor([12,12,30,24])
        active=(y.abs()*scale>1)
        info["label_above"]=(active & (y>0)).sum(0).tolist()
        info["label_below"]=(active & (y<0)).sum(0).tolist()
        info["mae_logits"]=((pred-y).abs()*scale).mean(0).tolist()
        info["active_sign_accuracy"]=((active & ((pred>0)==(y>0))).sum(0)/active.sum(0).clamp(min=1)).tolist()
        for label,long in (("near",False),("far",True)):
            eligible=(x[:,18]>0)&(x[:,10]==0)&((x[:,11]>=1.)==long)
            info[label+"_available"]=int(eligible.sum())
            if eligible.any():
                info[label+"_p05_goal"]=float((12*pred[eligible,0]).quantile(.05))
    elif name in EXTRA_HEADS:
        info["mae"]=(pred-y).abs().mean(0).tolist()
        info["p95"]=(pred-y).abs().quantile(.95,dim=0).tolist()
        k=8 if name=="attention" else 0
        chosen,desired=pred[:,k:]>0,y[:,k:]>0
        info["tp"]=(chosen & desired).sum(0).tolist()
        info["fp"]=(chosen & ~desired).sum(0).tolist()
        info["fn"]=(~chosen & desired).sum(0).tolist()
        info["tn"]=(~chosen & ~desired).sum(0).tolist()
        if name=="support":
            on=desired[:,0]
            info["positive_mae"]=(pred[on,1:]-y[on,1:]).abs().mean(0).tolist()
        if name=="attention":
            heading=lambda v: torch.atan2(v[:,1],1+v[:,0])
            d=(heading(pred)-heading(y))
            a=torch.atan2(d.sin(),d.cos()).abs().rad2deg()
            directional=y[:,5]+1 < .90
            info["directional_count"]=int(directional.sum())
            info["directional_deg_mean"]=a[directional].mean().item()
            info["directional_deg_p95"]=a[directional].quantile(.95).item()
    elif name=="survey":
        # Latent lesson outcomes are stochastic. Report held-out realized
        # utility of taking positive bids rather than only label accuracy.
        called=pred>0
        info["bids"]=called.sum(0).tolist()
        info["realized_gain_per_subject"]=(y*called).mean(0).tolist()
        info["bids_by_relation"]=[(called & (x[:,i:i+1]>0)).sum(0).tolist() for i in (0,1)]
    else:
        info["mae"] = (pred-y).abs().mean(0).tolist()
        info["sign_accuracy"] = ((pred>0)==(y>0)).float().mean(0).tolist()
    return info


def make_lesson(name,formation="original",field_practice="spread",skill_practice="original",
                long_trips=False,flag_practice="split",patrol_practice="screen",
                bow_practice="original",courier="normal"):
    """Use identical label construction in production fits and optimizer comparisons."""
    generator = getattr(lessons, name)
    def lesson(n,role,device):
        if name in ("track","fight"):
            return generator(n,role,device,bow=bow_practice)
        if name=="skill":
            return generator(n,role,device,practice=skill_practice)
        if name=="relay":
            return generator(n,role,device,long_trips=long_trips,courier=courier)
        if name=="recovery":
            return generator(n,role,device,practice=flag_practice)
        if name=="patrol":
            return generator(n,role,device,practice=patrol_practice)
        if name=="plan" and formation!="original":
            x,y=generator(n,role,device,formation=True)
            return x,tactics.choose(x,y,role,formation)
        x,y=generator(n,role,device)
        if name=="dispatch" and field_practice!="spread":
            y=tactics.deployment(x,y,role,field_practice)
        if name=="balance":
            y=tactics.reinforcement(x,y,role,field_practice)
        if name=="consult":
            y=tactics.consultation(x,y,field_practice)
        if name=="rank" and formation!="original":
            y=tactics.assign(x,y,role,formation)
        return x,y
    return lesson


def optimize(model, role, name, device, steps, seed, batch_size, formation, rate_scale=1.,field_practice="spread",
             skill_practice="original",preserve_skills=False,long_trips=False,flag_practice="split",
             patrol_practice="screen",bow_practice="original",courier="normal",grokfast=False,
             attention_practice="scout"):
    torch.manual_seed(seed + 104729*(list(ALL_MODULES).index(name)+1))
    net = module(model,name,initialize=True)
    teacher=copy.deepcopy(net).requires_grad_(False).eval() if name=="skill" and preserve_skills else None
    if name in ("support","incantation"):
        import approach_lessons
        lesson=getattr(approach_lessons,name)
    elif name in EXTRA_HEADS:
        def lesson(n,role,device):
            return getattr(attention_lessons,name)(n,role,device,attention_practice)
    else:
        lesson=make_lesson(name,formation,field_practice,skill_practice,long_trips,
                           flag_practice,patrol_practice,bow_practice,courier)
    is_time = name == "history"
    size = 192 if is_time else batch_size
    cuda = device.type == "cuda"
    rate = (.005 if is_time else .006)*rate_scale
    lr = torch.tensor(rate,device=device)
    opt = torch.optim.AdamW(net.parameters(), lr=lr if cuda else rate, weight_decay=.0005, fused=cuda, capturable=cuda)
    ema = Grokfast(net.parameters()) if grokfast else None

    def update():
        opt.zero_grad(set_to_none=True)
        x,y = lesson(size, role, device)
        p=net(x)
        if teacher is not None:
            # Distill the earlier scores outside the part of the input
            # distribution we intended to change. The teacher never sees
            # the game or any of the native evaluation examples.
            original=teacher(x)
            change=x[:,35]>0 if role==3 else (x[:,25]>0)&(x[:,1]>0)
            y=torch.where(change[:,None],y,original)
        loss=objective(name,p,y)
        loss.backward()
        if ema is not None:
            ema.apply()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        opt.step()
        return loss.detach()

    evaluation = lesson(768 if is_time else 16384, role, device)
    start = evaluate(net,name,evaluation)
    t0 = time.monotonic()
    checks = []
    if cuda:
        side = torch.cuda.Stream()
        side.wait_stream(torch.cuda.current_stream())
        with torch.cuda.stream(side):
            for _ in range(4):
                update()
        torch.cuda.current_stream().wait_stream(side)
        g = torch.cuda.CUDAGraph()
        with torch.cuda.graph(g):
            recorded = update()
        # The capture records commands. A replay performs the next update.
        count = 4
    else:
        count = 0
    marks = {steps//4,steps//2,steps*3//4,steps}
    for step in range(count+1, steps+1):
        r = rate*(.025+.975*(.5+.5*math.cos(math.pi*step/steps)))
        if cuda:
            lr.fill_(r)
            g.replay()
            loss = recorded
        else:
            opt.param_groups[0]['lr'] = r
            loss = update()
        if step in marks:
            if not torch.isfinite(loss):
                raise RuntimeError(f"{name} failed at step {step}")
            result = evaluate(net,name,evaluation)
            checks.append({"step":step, "batch":float(loss), **result})
            print(role,name,step,"loss",round(result['loss'],6),"seconds",round(time.monotonic()-t0,2),flush=True)
    return {"base_lr":rate,"optimizer":"AdamW","clip_norm":1,"updates":steps,"batch_size":size,
            "lesson_seed":seed,"gradient_filter":None if ema is None else
            {"name":"Grokfast","decay":ema.decay,"gain":ema.gain,"before_clipping":True},
            "seconds":time.monotonic()-t0,"before":start,"checks":checks}


def references(model, path):
    result = {}
    model.eval()
    with torch.no_grad():
        for name, sizes in SHAPES.items():
            x = torch.randn((9,sizes[0]))
            result[name]={"x":x.tolist(),"y":model[name](x).tolist()}
        x,_ = lessons.history(2,0,"cpu",length=52)
        state = (torch.zeros(2,16),)*6+(torch.zeros(2,2),)
        ys = []
        for inputs in x.unbind():
            y,state = model["history"].step(inputs,state)
            ys.append(y.tolist())
        result["history"]={"x":x.tolist(),"y":ys,"final":[s.tolist() for s in state]}
        for name, sizes in EXTRA.items():
            x = torch.randn((9,sizes[0]))
            result[name]={"x":x.tolist(),"y":model[name](x).tolist()}
        for name in EXTRA_HEADS:
            x=torch.randn((9, EXTRA[name+"_in"][0]))
            result[name]={"x":x.tolist(),"y":module(model,name)(x).tolist()}
    path.write_text(json.dumps(result,separators=(',',':')))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--models",type=Path,required=True)
    ap.add_argument("--evidence",type=Path,required=True)
    ap.add_argument("--source",type=Path)
    convert=ap.add_mutually_exclusive_group()
    convert.add_argument("--extend-v4",action="store_true",help="Explicitly extend v4 source with zero residual weights")
    convert.add_argument("--extend-v5",action="store_true",help="Extend v5 with zero-initialized sensor connections and skill readout")
    convert.add_argument("--extend-v6",action="store_true",help="Retain v6 actions and disconnect new skills")
    convert.add_argument("--extend-v7",action="store_true",help="Retain v7 actions and zero the new tactical weights")
    convert.add_argument("--extend-v8",action="store_true",help="Retain v8 actions with disconnected motion and strategy residuals")
    convert.add_argument("--extend-v9",action="store_true",help="Retain v9 with motion history disconnected")
    convert.add_argument("--extend-v10",action="store_true",help="Retain v10 with the independent survey disconnected")
    convert.add_argument("--extend-v11",action="store_true",help="Retain v11 with the new formation and plan readouts disconnected")
    convert.add_argument("--extend-v12",action="store_true",help="Retain v12 with zero equipment-conditioned weights")
    convert.add_argument("--extend-v13",action="store_true",help="Retain v13 with zero flag readout")
    convert.add_argument("--extend-v14",action="store_true",help="Retain v14 with zero escort readout")
    convert.add_argument("--extend-v15",action="store_true",help="Retain v15 with zero departure readout")
    convert.add_argument("--extend-v16",action="store_true",help="Retain v16 with zero dispatch readout")
    convert.add_argument("--extend-v17",action="store_true",help="Retain v17 with silent team requests and zero corrections")
    convert.add_argument("--extend-v18",action="store_true",help="Retain v18 with zero detour corrections")
    convert.add_argument("--extend-v19",action="store_true",help="Retain v19 with a silent directional floor readout")
    convert.add_argument("--extend-v20",action="store_true",help="Retain v20 with zero recovery bids")
    convert.add_argument("--extend-v21",action="store_true",help="Retain v21 with zero patrol bids")
    convert.add_argument("--extend-v22",action="store_true",help="Retain v22 with zero movement corrections to aim")
    convert.add_argument("--extend-v23",action="store_true",help="Retain v23 with zero release corrections")
    convert.add_argument("--extend-v24",action="store_true",help="Keep v24 sweeps with learned attention disconnected")
    convert.add_argument("--extend-v25",action="store_true",help="Keep v25 attention and disconnect approach, bearing and rune adjustments")
    ap.add_argument("--copy-only",action="store_true",help="Export references without optimization")
    ap.add_argument("--carry",action="store_true",help="Copy the remaining roles from --source unchanged")
    ap.add_argument("--roles",nargs="+",type=int,default=list(ROLES),choices=ROLES)
    ap.add_argument("--seed",type=int,default=386031)
    ap.add_argument("--data-seed",type=int,help="Override the lesson seed independently of weight initialization")
    ap.add_argument("--grokfast",action="store_true",help="Add twice the 0.98 gradient EMA before norm clipping")
    ap.add_argument("--deterministic",action="store_true",help="Require deterministic Torch kernels")
    ap.add_argument("--device",default="cuda")
    ap.add_argument("--scale",type=float,default=1.)
    ap.add_argument("--rate-scale",type=float,default=1.,help="Scale the initial learning rate when fine-tuning")
    ap.add_argument("--batch",type=int,default=2048)
    ap.add_argument("--formation",choices=tactics.FORMATIONS,default="original")
    ap.add_argument("--field-practice",choices=tactics.FIELD_PRACTICE,default="spread")
    ap.add_argument("--long-trips",action="store_true",help="Include distant flag trips and train their goal margin")
    ap.add_argument("--flag-practice",choices=("split","rush","guard","raid","breakout","intercept","deny"),default="split")
    ap.add_argument("--patrol-practice",choices=("screen","wall","flank","column","sentry","rear",
                                               "support","runner","rally","press","counter","rescue","sortie",
                                               "cover","relief"),default="screen")
    ap.add_argument("--courier",choices=("normal","run","break"),default="normal")
    ap.add_argument("--bow-practice",choices=("original","volley","quick","steady","near"),default="original")
    ap.add_argument("--skill-practice",choices=skill_lessons.PRACTICES,default="original")
    ap.add_argument("--preserve-skills",action="store_true",
                    help="Distill the source policy outside the practiced states")
    ap.add_argument("--attention-practice",choices=attention_lessons.PRACTICES,default="scout")
    ap.add_argument("--modules",nargs="+",choices=list(ALL_MODULES),default=list(SCHEDULE))
    opts=ap.parse_args()
    if opts.carry and not opts.source:
        ap.error("--carry requires a source roster")
    if opts.preserve_skills and (not opts.source or opts.modules!=["skill"] or not set(opts.roles)<={1,3,6}):
        ap.error("--preserve-skills requires source banks, the skill module and roles 1, 3 or 6")
    conversions = [flag for key,flag in vars(opts).items() if key.startswith("extend_v")]
    if (opts.copy_only or any(conversions)) and not opts.source:
        ap.error("Conversion requires a source")
    if (not math.isfinite(opts.scale) or opts.scale<=0 or opts.batch<=0 or
            not math.isfinite(opts.rate_scale) or opts.rate_scale<=0):
        ap.error("Expected a finite positive schedule and batch")
    if len(set(opts.roles))!=len(opts.roles) or len(set(opts.modules))!=len(opts.modules):
        ap.error("Repeated role or module")
    if not opts.copy_only:
        directed=opts.attention_practice in attention_lessons.DIRECTED
        if ("bearing" in opts.modules)!=("attention" in opts.modules and directed):
            ap.error("Directed attention requires paired bearing and aperture training")
    device=torch.device(opts.device)
    if opts.models.exists() or opts.evidence.exists() or opts.models.resolve()==opts.evidence.resolve():
        raise FileExistsError("Choose fresh, separate model and evidence folders")
    opts.models.mkdir(parents=True)
    opts.evidence.mkdir(parents=True)
    torch.set_num_threads(2)
    torch.set_float32_matmul_precision("highest")
    if opts.deterministic:
        torch.use_deterministic_algorithms(True)
    files={file.name:hashlib.sha256(file.read_bytes()).hexdigest() for file in sorted(Path(__file__).parent.glob("*.py"))}
    for role in (ROLES if opts.carry else opts.roles):
        copy_only=opts.copy_only or role not in opts.roles
        if (opts.evidence.parent/"STOP_NEW_JOBS").exists():
            raise InterruptedError("STOP_NEW_JOBS")
        path=opts.models/f"role-{role}.field"
        if path.exists():
            raise FileExistsError(path)
        seed=opts.seed+role*1009
        torch.manual_seed(seed)
        model=make_model()
        info={"role":role,"unit":NAMES[role],"seed":seed,"modules":{},"torch":str(torch.__version__),
              "device":torch.cuda.get_device_name() if device.type=="cuda" else "CPU","files":files,
              "command":sys.argv, "lessons":"randomized observations, synthetic expert targets",
              "optimizer_restart":not copy_only,"no_native_or_heldout_trajectories":True}
        if opts.source:
            base=opts.source/path.name
            info["initial_seed"]=read_into(model,role,base,extend_v4=opts.extend_v4,extend_v5=opts.extend_v5,
                                           extend_v6=opts.extend_v6,extend_v7=opts.extend_v7,extend_v8=opts.extend_v8,extend_v9=opts.extend_v9,
                                           extend_v10=opts.extend_v10,extend_v11=opts.extend_v11,extend_v12=opts.extend_v12,
                                           extend_v13=opts.extend_v13,extend_v14=opts.extend_v14,extend_v15=opts.extend_v15,
                                           extend_v16=opts.extend_v16,extend_v17=opts.extend_v17,
                                           extend_v18=opts.extend_v18,extend_v19=opts.extend_v19,extend_v20=opts.extend_v20,
                                           extend_v21=opts.extend_v21,extend_v22=opts.extend_v22,
                                           extend_v23=opts.extend_v23,extend_v24=opts.extend_v24,extend_v25=opts.extend_v25)
            info["base_sha256"]=hashlib.sha256(base.read_bytes()).hexdigest()
        info["initial"] = hashlib.sha256(b''.join(p.detach().numpy().tobytes() for p in model.parameters())).hexdigest()
        model.to(device)
        print("Fitting",role,NAMES[role],seed,flush=True)
        for name in ([] if copy_only else opts.modules):
            steps=max(12,round(opts.scale*ALL_MODULES[name]))
            lesson_seed=opts.data_seed if opts.data_seed is not None else seed
            info["modules"][name]=optimize(model,role,name,device,steps,lesson_seed,opts.batch,opts.formation,opts.rate_scale,
                                           opts.field_practice,opts.skill_practice,opts.preserve_skills,opts.long_trips,
                                           opts.flag_practice,opts.patrol_practice,opts.bow_practice,opts.courier,opts.grokfast,
                                           opts.attention_practice)
            (opts.evidence/f"fit-{role}.json").write_text(json.dumps(info,indent=2))
        model.cpu()
        info["file"]=export(model,role,info["initial_seed"] if copy_only else seed,path)
        if copy_only and not any(conversions):
            if info["file"]["sha256"]!=info["base_sha256"]:
                raise ValueError("Unoptimized model changed")
        copy=make_model()
        read_into(copy,role,path)
        if not all(torch.equal(a,b) for a,b in zip(copy.parameters(),model.parameters())):
            raise ValueError("Roundtrip weights differ")
        torch.manual_seed(seed+428003)
        references(copy,opts.evidence/f"reference-{role}.json")
        (opts.evidence/f"fit-{role}.json").write_text(json.dumps(info,indent=2))
        print("Exported",role,info["file"],flush=True)


if __name__ == "__main__":
    main()
