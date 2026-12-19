"""Read-only frozen-data audit and small-input steering learnability checks."""
import argparse
import collections
import hashlib
import json
import math
from pathlib import Path
import struct

def solve(matrix,rhs):
    n=len(rhs);a=[list(row)+[rhs[i]] for i,row in enumerate(matrix)]
    for j in range(n):
        at=max(range(j,n),key=lambda i:abs(a[i][j]));a[j],a[at]=a[at],a[j]
        if abs(a[j][j])<1e-14:raise ValueError("Singular steering probe")
        scale=a[j][j];a[j]=[v/scale for v in a[j]]
        for i in range(n):
            if i!=j:
                scale=a[i][j];a[i]=[v-scale*w for v,w in zip(a[i],a[j])]
    return [row[-1] for row in a]

def features(record,variant):
    s=record["self"];r=record["target"]
    present=r is not None
    r=r or [0.]*64
    flat=math.hypot(r[2],r[3]);length=math.hypot(flat,r[4])
    geometry=[r[2]/max(flat,1e-8),r[3]/max(flat,1e-8),flat/max(length,1e-8),r[4]/max(length,1e-8),math.log1p(max(0,r[5]))/math.log(17)]
    pitch=[math.sin(s[7]),math.cos(s[7])]
    return [1.]+({"constant":[],"own_pitch_only":pitch,"target_geometry_only":geometry,
                 "aim_core":geometry+pitch+[float(present),s[19]/math.pi]}[variant])

def fit(records,variant,exposure):
    train=[r for r in records if r["episode"]<4]
    design=[features(r,variant) for r in train];d=len(design[0])
    weights=[r["presentations"] if exposure else 1 for r in train]
    # Fit and center using training episodes only. Separate the intercept from
    # constant presence/rate channels; no held-out row tunes the penalty.
    total=sum(weights);mean=[sum(w*x[j] for w,x in zip(weights,design))/total for j in range(d)]
    mean[0]=0.
    scale=[1.]+[max(1e-6,math.sqrt(sum(w*(x[j]-mean[j])**2 for w,x in zip(weights,design))/total)) for j in range(1,d)]
    design=[[(v-mean[j])/scale[j] for j,v in enumerate(x)] for x in design]
    gram=[[sum(w*x[i]*x[j] for w,x in zip(weights,design)) for j in range(d)] for i in range(d)]
    penalty=total*1e-4
    for i in range(d):gram[i][i]+=penalty if i else 1e-8
    coefficients=[]
    for axis in range(2):
        rhs=[sum(w*x[i]*math.tanh(r["label"][axis]) for w,x,r in zip(weights,design,train)) for i in range(d)]
        coefficients.append(solve(gram,rhs))
    return {"variant":variant,"input_channels":d-1,"sample_weighting":"actual32update_window_presentations" if exposure else "uniform_unique_rows",
            "train_mean":mean,"train_scale":scale,"coefficients":coefficients,"ridge_penalty":penalty}

def prediction(model,r):
    x=[(v-model["train_mean"][j])/model["train_scale"][j] for j,v in enumerate(features(r,model["variant"]))]
    return [r["self"][19]*max(-.98,min(.98,sum(w*v for w,v in zip(axis,x)))) for axis in model["coefficients"]]

def score(model,records):
    result={}
    for name,selected in (("all",records),("opening_0_15",[r for r in records if r["decision"]<16]),
                          ("large_corrections",[r for r in records if max(abs(v) for v in r["teacher_rate"])>=.3])):
        axes=[]
        for axis in range(2):
            errors=[prediction(model,r)[axis]-r["teacher_rate"][axis] for r in selected]
            active=[r for r in selected if abs(r["teacher_rate"][axis])>=.105]
            axes.append({"rmse_rad_s":math.sqrt(sum(e*e for e in errors)/len(errors)) if errors else None,
                         "bias_rad_s":sum(errors)/len(errors) if errors else None,
                         "active_sign_rows":len(active),"active_sign_correct":sum(prediction(model,r)[axis]*r["teacher_rate"][axis]>0 for r in active)})
        result[name]={"rows":len(selected),"yaw":axes[0],"pitch":axes[1],
                      "joint_rate_rmse_rad_s":math.sqrt(sum(a["rmse_rad_s"]**2 for a in axes)/2) if selected else None}
    return result

def coverage(records):
    signs={}
    for axis,name in enumerate(("yaw","pitch")):
        signs[name]={side:{"unique_rows":sum(test(r["teacher_rate"][axis]) for r in records),
                          "training_presentations":sum(r["presentations"] for r in records if test(r["teacher_rate"][axis]))}
                     for side,test in (("negative_large",lambda v:v<=-.3),("positive_large",lambda v:v>=.3),("small",lambda v:abs(v)<.3))}
    return {"rows":len(records),"signed_corrections_rad_s_threshold":.3,"signs":signs,
            "episodes":[{"episode":r["episode"],"initial_teacher_yaw_rad_s":r["teacher_rate"][0],"initial_teacher_pitch_rad_s":r["teacher_rate"][1]} for r in records if r["decision"]==0],
            "teacher_already_aligned_rows":sum(max(abs(v) for v in r["teacher_rate"])<=.105 for r in records),
            "opening_unique_rows":sum(r["decision"]<16 for r in records),
            "opening_training_presentations":sum(r["presentations"] for r in records if r["decision"]<16),
            "total_training_presentations":sum(r["presentations"] for r in records),
            "primary_positive_rows":sum(bool(r["requests"]&(1<<6)) for r in records),
            "release_positive_rows":sum(bool(r["requests"]&(1<<4)) for r in records)}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path);parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--dataset",type=Path)
    parser.add_argument("--balanced-windows",action="store_true")
    args=parser.parse_args();root=args.root.resolve(strict=True);output=args.output.resolve()
    output.relative_to(root/"out");output.mkdir(parents=True,exist_ok=False)
    reference=root/"out/activation-lab-20261120/direct-lstm-archer-swordsman-32"
    source=(args.dataset.resolve() if args.dataset else reference/"runtime/out/activation-lab-20261120/native-teacher.bin");source.relative_to(root/"out");raw=source.read_bytes()
    digest=hashlib.sha256(raw).hexdigest()
    if not args.dataset:
        manifest=json.loads((reference/"input-snapshot.json").read_text())
        assert next(v for v in manifest if v["path"]=="out/activation-lab-20261120/native-teacher.bin")["sha256"]==digest
    header=struct.unpack_from("<8s8IQ",raw)
    assert header[0]==b"AHTDATA1" and header[1] in (1,2) and header[2]==1 and header[3]==(48 if header[1]==1 else 80) and header[4:9]==(25168,25096,48,640,1),"Unknown frozen observation ABI"
    assert len(raw)==header[3]+640*25168 and 24+25096+48==25168
    seeds=struct.unpack_from("<8I",raw,48) if header[1]==2 else tuple(921137+e if e<4 else 0x80000000|(348171+e-4) for e in range(8))
    assert len({s&0x7fffffff for s in seeds})==8
    presented=collections.Counter()
    for u in range(32):
        episode=u%4;start=(0,0,16,48)[(u//4)%4] if args.balanced_windows else ((u//4)%4)*16
        presented.update((episode,t) for t in range(start,start+32))
    records=[]
    for i in range(640):
        offset=header[3]+i*25168;episode,seed,role,decision,tick,split=struct.unpack_from("<6I",raw,offset)
        assert (episode,role,decision,split)==(i//80,1,i%80,0 if i<320 else 1)
        assert seed==seeds[episode]
        s=list(struct.unpack_from("<256f",raw,offset+24));label=struct.unpack_from("<6f6I",raw,offset+24+25096)
        assert all(math.isfinite(v) for v in s+list(label[:6])) and label[8]<=64 and label[9]<=64
        candidates=[]
        for row in range(25):
            r=list(struct.unpack_from("<64f",raw,offset+24+1024+row*256))
            # ABI verified above: TypedSelfFacts512 bytes; TypedObjectFacts112.
            known=struct.unpack_from("<I",raw,offset+24+17416+512+row*112+24)[0]
            if r[0]>0 and r[10]<0 and r[11]>0 and r[26]>0 and known:
                candidates.append((r[5],row,r))
        selected=min(candidates,key=lambda v:(v[0],v[1])) if candidates else None
        # Selection uses physical observations only, never the teacher's label.
        records.append({"episode":episode,"decision":decision,"self":s,"target":selected[2] if selected else None,
                        "target_row":selected[1] if selected else 64,"label_focus":label[8],"label":list(label[:4]),
                        "requests":label[11],"teacher_rate":[s[19]*math.tanh(label[a]) for a in range(2)],
                        "presentations":presented[episode,decision]})
    train=records[:320];held=records[320:]
    models=[]
    for variant in ("constant","own_pitch_only","target_geometry_only","aim_core"):
        for exposure in (False,True):
            model=fit(records,variant,exposure)
            model["train"]=score(model,train);model["held_out"]=score(model,held);models.append(model)
    report={"source":str(source),"source_sha256":digest,"abi_checked":True,"training_rows":320,"held_out_rows":320,
            "dataset_format_version":header[1],"replay_starts":[0,0,16,48] if args.balanced_windows else [0,16,32,48],
            "training":coverage(train),"held_out":coverage(held),"visible_observable_target_rows":sum(r["target"] is not None for r in records),
            "observable_target_selector_matches_teacher":sum(r["target_row"]==r["label_focus"] for r in records),
            "models":models,"model_scope":"Small CPU linear-readout learnability diagnostics; no native commands or neural optimizer updates",
            "aim_core_features":["target.direction.horizontal.cos","target.direction.horizontal.sin","target.elevation.cos","target.elevation.sin","target.distance.log1p","self.pitch.sin","self.pitch.cos","target.present_known","self.look_rate_limit"],
            "limitations":["Four train and four held-out teacher episodes only; frames are temporally correlated",
                           "These held-out episodes already served earlier model selection; fresh native seeds are required for confirmation",
                           "No native inference, hits or competency measured; teacher-trajectory fit is not closed-loop skill",
                           "Only raw floating observation channels are parsed; no claim about all13590encoded columns' variation",
                           "The target selector is observable nearest visible eligible enemy pooling, not learned multi-target attention",
                           "No teacher aim/error/lead or action label is supplied as an input"]}
    (output/"input-audit.json").write_text(json.dumps(report,indent=2,allow_nan=False)+"\n")
    compact={"coverage":{"train":report["training"],"held_out":report["held_out"]},
             "readout_held_out":[{"variant":m["variant"],"weighting":m["sample_weighting"],"all_rmse":m["held_out"]["all"]["joint_rate_rmse_rad_s"],
                                  "opening_rmse":m["held_out"]["opening_0_15"]["joint_rate_rmse_rad_s"]} for m in models]}
    (output/"summary.json").write_text(json.dumps(compact,indent=2,allow_nan=False)+"\n")
    print(json.dumps(compact))

if __name__=="__main__":main()
