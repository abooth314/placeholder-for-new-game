"""Pinned oracle/collect batches only. Default is read-only preflight, no launch."""
from __future__ import annotations
import argparse
import copy
import ctypes
import datetime as dt
import hashlib
import json
import mmap
import os
from pathlib import Path
import shutil
import struct
import subprocess
import time
import uuid
try:
    from . import common as io, runner, protocol
    from .qualification_bootstrap import peak_working_set
except ImportError:
    import common as io
    import runner, protocol
    from qualification_bootstrap import peak_working_set

SCENARIO_NAMES=("mount-long","mount-near","navigation-raw","navigation-route","capture","capture-bait","goal-allocation","focus-support","cover-reacquire","defend-post")

def snapshot(path):
    raw=io.read_bytes(path)
    return json.loads(raw.decode("utf-8-sig")), {"path":str(Path(path).resolve(strict=True)),"bytes":len(raw),"sha256":hashlib.sha256(raw).hexdigest()}

def physical_available():
    class Status(ctypes.Structure):
        _fields_=[("length",ctypes.c_uint32),("load",ctypes.c_uint32)]+[(n,ctypes.c_uint64) for n in
            ("physical","available_physical","commit","available_commit","virtual","available_virtual","extended")]
    value=Status();value.length=ctypes.sizeof(value)
    io.require(ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(value)),"Cannot inspect physical headroom")
    return value.available_physical

def resident_bytes(pid):
    from ctypes import wintypes as w
    class Counters(ctypes.Structure):
        _fields_=[("cb",w.DWORD),("faults",w.DWORD)]+[(n,ctypes.c_size_t) for n in
            ("peak","working","peak_paged","paged","peak_nonpaged","nonpaged","pagefile","peak_pagefile","private")]
    kernel=ctypes.WinDLL("kernel32",use_last_error=True)
    kernel.OpenProcess.argtypes=[w.DWORD,w.BOOL,w.DWORD];kernel.OpenProcess.restype=w.HANDLE;kernel.CloseHandle.argtypes=[w.HANDLE]
    handle=kernel.OpenProcess(0x410,False,pid)
    if not handle: return 0 # unknown ownership/access reserves the full pending allowance
    try:
        value=Counters();value.cb=ctypes.sizeof(value)
        get=ctypes.WinDLL("psapi",use_last_error=True).GetProcessMemoryInfo;get.argtypes=[w.HANDLE,ctypes.c_void_p,w.DWORD]
        return min(value.working,value.private) if get(handle,ctypes.byref(value),ctypes.sizeof(value)) else 0
    finally: kernel.CloseHandle(handle)

def physical_gate(available, proposed, active, reserve=2*io.GIB):
    pending=sum(max(0,row["budget"]-row["resident"]) for row in active)
    required=reserve+proposed+pending
    return {"allowed":available>=required,"available_physical_bytes":available,"required_physical_bytes":required,
            "reserve_bytes":reserve,"new_child_budget_bytes":proposed,"active_pending_growth_bytes":pending,"active_reservations":active}

def process_details(process,command):
    from ctypes import wintypes as w
    kernel=ctypes.WinDLL("kernel32",use_last_error=True)
    kernel.GetProcessTimes.argtypes=[w.HANDLE,*([ctypes.POINTER(w.FILETIME)]*4)]
    values=[w.FILETIME() for _ in range(4)]
    io.require(kernel.GetProcessTimes(int(process._handle),*(ctypes.byref(v) for v in values)),"Cannot inspect completed child times")
    ticks=[(v.dwHighDateTime<<32)|v.dwLowDateTime for v in values]
    return {"pid":process.pid,"command":command,"exit_code":process.returncode,"creation_filetime":ticks[0],"exit_filetime":ticks[1],
            "actual_child_elapsed_seconds":(ticks[1]-ticks[0])/10**7,"actual_process_cpu_seconds":(ticks[2]+ticks[3])/10**7,
            "peak_working_set_bytes":peak_working_set(process)}

def validate_teacher(report,job,exit_code,required_recipe):
    io.require(job["mode"] in ("qualify","collect") and exit_code in (0,2),"Only completed oracle/corpus exits0/2 are policy-independent results")
    io.require(report.get("schema")=="typed-growth-result-v1" and report.get("completed") is True and report["job"]==job and
               report["role"]==job["role"] and report["mode"]==job["mode"] and report["training_launched"] is False,
               "Incomplete or mismatched teacher report")
    rows=report["teacher_episodes"];io.require(len(rows)==len(job["cases"]),"Missing teacher cases")
    for actual,case in zip(rows,job["cases"]):
        expected_oracle=required_recipe.get("oracle_revision")
        io.require(actual.get("oracle_revision")==expected_oracle,"Oracle revision requires an explicit matching immutable plan")
        io.require(all(actual[k]==value for k,value in (("role_index",job["role"]),("scenario",case["scenario"]),("seed",case["seed"]),
                   ("layout",case["layout"]),("split",job["partition"]),("seconds",case["horizon_seconds"]))),"Teacher exact case identity differs")
        io.require(actual["teacher_actions_executed"] is True and actual["accepted_training_updates"]==0 and actual["rejected_training_updates"]==0 and
                   actual["recurrent_continuity_max_error"]==0 and actual["initial_incoming_memory_max_abs"]==0 and actual["missed_native_decisions"]==0,
                   "Teacher updated, missed decisions or leaked recurrent state")
        recipe=actual["physical_recipe"]
        expected={**required_recipe["fields"],**required_recipe.get("by_scenario",{}).get(case["scenario"],{})}
        for key,value in expected.items():
            actual_value=recipe
            for part in key.split("."):actual_value=actual_value[part]
            io.require(actual_value==value,"Physical recipe version/field is not admitted by the immutable plan")
        io.require(all(key in expected for key in recipe if key in ("version","revision") or key.endswith("_revision")),
                   "A recipe revision requires explicit fields in a new immutable plan")
        io.require(recipe["admission"]["passed"] is True and
                   all(recipe[k]==case[k] for k in ("seed","layout","scenario")) and recipe["requested_geometry_fnv1a64"] and recipe["admitted_geometry_fnv1a64"],
                   "Physical recipe/admission differs")
    passed=all(row["passed"] is True for row in rows)
    io.require(report["fixture_qualification_passed"] is passed and exit_code==(0 if passed else 2),"Native exit/fixture completion classification differs")
    return {"fixture_qualification_passed":passed,"completed_unsolved":not passed,"episodes":rows,"policy_score":None,
            "total_seconds":report["total_seconds"],"partition":job["partition"],"role":job["role"],"mode":job["mode"]}

def corpus_identity(job,summary):
    output=Path(job["output_directory"]);metadata,metadata_pin=snapshot(output/"corpus.json");binary=output/"corpus.bin"
    io.require(job["partition"]=="train" and summary["fixture_qualification_passed"] and metadata["schema"]=="typed-microarena-corpus-v1" and
               metadata["version"]==1 and metadata["no_model_memory_labels"] is True and metadata["episode_count"]==len(summary["episodes"]),"Unqualified corpus/partition")
    io.require([e["metrics"] for e in metadata["episodes"]]==summary["episodes"],"Corpus metadata differs from actual oracle outcomes")
    with binary.open("rb") as stream, mmap.mmap(stream.fileno(),0,access=mmap.ACCESS_READ) as data:
        magic,version,schema,header,frame,obs,label,count,episodes,fnv=struct.unpack_from("<8s8IQ",data)
        io.require(magic==b"TMICRO1\0" and version==1 and header==48 and schema==metadata["typed_schema"] and frame==metadata["frame_bytes"] and
                   obs==metadata["observation_bytes"] and label==metadata["label_bytes"] and count==metadata["frame_count"] and episodes==metadata["episode_count"] and
                   f"{fnv:016x}"==metadata["frames_fnv1a64"] and len(data)==header+frame*count,"Corpus header/length/metadata ABI differs")
        offset=0
        for episode in metadata["episodes"]:
            metrics=episode["metrics"];io.require(episode["offset"]==offset and episode["count"]>=32,"Episode offsets/window bounds differ")
            for decision in range(episode["count"]):
                e,d,t,seed,role,scenario,layout,split=struct.unpack_from("<8I",data,header+(offset+decision)*frame)
                if decision==0: first=t
                io.require(e==metrics["episode"] and d==decision and t==first+3*decision and seed==metrics["seed"] and role==job["role"] and
                           layout==metrics["layout"] and split==0 and scenario==SCENARIO_NAMES.index(metrics["scenario"]),"Corpus TRAIN frame identity/cadence/class differs")
            offset+=episode["count"]
        io.require(offset==count,"Corpus frame coverage differs")
    return {"binary":io.identity(binary),"metadata":metadata_pin,"header_metadata_fnv_matched":True,"all_frame_identities_checked":True,
            "payload_fnv_recheck":"Native read_corpus must recheck full payload FNV before any training; independent SHA pinned here"}

class TeacherRunner(runner.Runner):
    """Reuse coordinator lease/thread pool/stop/drain/status; specialize teacher IO."""
    def __init__(self,config): super().__init__(config);self.budgets={}

    def update(self):
        with self.lock:
            if self.state: self.state["completed_unsolved"]=sum(row.get("completed_unsolved",False) for row in self.state["jobs"])
        super().update()

    def commit_teacher(self,item):
        job=item["job"];exit_path=self.output/"processes"/(job["id"]+".json");process,process_pin=snapshot(exit_path)
        io.require(process["exit_code"] in (0,2),"Resume requires launcher-owned successful/unsolved exit evidence")
        job_path=self.output/"native-jobs"/(job["id"]+".json");executed,executed_pin=snapshot(job_path)
        io.require(executed==job and process["command"]==[item["executable"]["path"],"--growth-job",str(job_path)] and
                   type(process["pid"]) is int and process["pid"]>0 and all(process.get(k,-1)>=0 for k in
                   ("actual_child_elapsed_seconds","actual_process_cpu_seconds","peak_working_set_bytes")),"Executed command/job/process evidence differs")
        result_path=Path(job["output_directory"])/"results.json";report,result_pin=snapshot(result_path)
        summary=validate_teacher(report,job,process["exit_code"],item["required_recipe"])
        if job["mode"]=="collect" and summary["fixture_qualification_passed"]: summary["corpus"]=corpus_identity(job,summary)
        elif job["mode"]=="qualify":
            io.require(not any((Path(job["output_directory"])/name).exists() for name in ("corpus.bin","corpus.json")),"Qualify must not publish a corpus")
        for pin in item["input_pins"]+[item["executable"],result_pin,process_pin]:io.verify(pin)
        record={"schema":"growth-teacher-complete-receipt-v1","state":"completed_unsolved" if summary["completed_unsolved"] else "complete",
                "id":job["id"],"definition":item,"definition_sha256":io.object_hash(item),"summary":summary,"process":process,"process_identity":process_pin,
                "native_result":result_pin,"log":io.identity(self.output/"logs"/(job["id"]+".log")),
                "executed_job":executed_pin,"verified_utc":io.now()}
        path=self.output/"receipts"/(job["id"]+".json")
        with self.lock:
            if path.exists():
                prior=io.read(path)
                for key in ("definition_sha256","summary","process","native_result","log","executed_job"):
                    io.require(prior[key]==record[key],"Existing completed receipt differs; never rewrite or rerun")
                return prior
            io.save(path,record)
        return record

    def work(self,item):
        job=item["job"];row=next(r for r in self.state["jobs"] if r["id"]==job["id"]);process=None;primary=None
        try:
            if self.abort.is_set(): return None
            io.immutable_json(self.output/"manifests"/(job["id"]+".json"),item)
            target=Path(job["output_directory"])
            if not (target/"results.json").exists():
                io.require(not target.exists(),"Interrupted/unowned output requires reviewed new plan; no overwrite")
                job_path=self.output/"native-jobs"/(job["id"]+".json");io.immutable_json(job_path,job)
                log=self.output/"logs"/(job["id"]+".log");io.require(not log.exists(),"Preserve prior unresolved log")
                io.retry(lambda:log.parent.mkdir(parents=True,exist_ok=True))
                while process is None and not self.stopped() and not self.abort.is_set():
                    with io.mutex("Local\\AsterhallowNativeExperimentLaunchV1"):
                        live=io.native_processes();budget=(4 if job["mode"]=="collect" else 3)*io.GIB
                        with self.lock: reservations=[{"pid":p["pid"],"budget":self.budgets.get(p["pid"],4*io.GIB),"resident":resident_bytes(p["pid"])} for p in live]
                        gate=physical_gate(physical_available(),budget,reservations)
                        with self.lock: row["physical_gate"]=gate
                        if len(live)<3 and gate["allowed"] and io.commit_available()>=4*io.GIB*(len(live)+1) and not self.held() and not self.stopped() and not self.abort.is_set():
                            for pin in item["input_pins"]+[item["executable"]]:io.verify(pin)
                            required=(512*1024**2+sum(c["horizon_seconds"]*10*25176 for c in job["cases"])) if job["mode"]=="collect" else 64*1024**2
                            io.require(shutil.disk_usage(self.output).free>=required,"Insufficient managed evidence/corpus storage")
                            command=[item["executable"]["path"],"--growth-job",str(job_path)]
                            with io.retry(lambda:log.open("x",encoding="utf-8")) as stream:
                                process=subprocess.Popen(command,cwd=self.config["runtime_root"],stdout=stream,stderr=subprocess.STDOUT,
                                    env=dict(os.environ,PATH=str(Path(item["executable"]["path"]).parent)+os.pathsep+os.environ.get("PATH","")))
                            with self.lock:
                                self.budgets[process.pid]=budget;row.update(state="running",pid=process.pid,command=command,launched_utc=io.now())
                        else:
                            with self.lock: row["state"]="waiting_for_resource_gate"
                    self.update()
                    if process is None:time.sleep(2)
                if process is None:
                    with self.lock:row["state"]="not_started"
                    return None
                while process.poll() is None:
                    for filename in ("progress.json","collection-progress.json"):
                        if (target/filename).exists():
                            value=io.read(target/filename) # strict telemetry IO; atomic producer, no swallowed errors
                            with self.lock:row[filename]=value
                    self.update();time.sleep(2)
                details=process_details(process,command);details["classification"]="completed_solved" if process.returncode==0 else "completed_unsolved" if process.returncode==2 else "infrastructure_or_admission_fault"
                with self.lock:row.update(native_exit_code=process.returncode,process=details)
                io.immutable_json(self.output/"processes"/(job["id"]+".json"),details)
                io.require(process.returncode in (0,2),f"Native infrastructure/admission exit{process.returncode}; preserve {target} and {log}")
            record=self.commit_teacher(item)
            with self.lock:row.update(state="complete",completed_unsolved=record["summary"]["completed_unsolved"],receipt=record)
            return record
        except Exception as error:
            primary=error;self.fail_safely(row,error,process);raise
        finally:self.final_update(row,process,primary)

def prepare(plan_path,runtime_path,output,workers=1,roles=None,partition=None,oracle_receipts=None):
    plan,plan_pin=snapshot(plan_path);runtime,runtime_pin=snapshot(runtime_path)
    io.require(workers in (1,2,3),"At most3 native processes")
    mode="qualify" if plan["schema"]=="activation-growth-oracle-plan-v1" else "collect" if plan["schema"]=="activation-growth-corpus-plan-preparation-v1" else None
    io.require(mode,"Launcher accepts oracle/corpus plans only, never training")
    exe=runtime["executable"];folder=Path(exe["path"]).resolve().parent
    expected_runtime=plan.get("required_runtime_config",plan.get("pending_runtime_config"))
    io.require(expected_runtime and Path(expected_runtime).resolve()==Path(runtime_path).resolve(),"A different frozen runtime requires a new explicit immutable plan")
    io.require(folder==Path(runtime_path).resolve().parent and set(runtime["runtime_dlls"])=={"libc++.dll","libunwind.dll"} and runtime["source_pins"],"Qualified adjacent frozen executable/DLL/source provenance required")
    pins=[plan_pin,runtime_pin,runtime["freeze_manifest"],*runtime["runtime_dlls"].values(),*runtime["source_pins"]]
    for pin in pins+[exe]:io.verify(pin)
    frozen=io.read(runtime["freeze_manifest"]["path"])
    io.require(frozen["passed"] is True and frozen["executables"]["curved_typed_growth_lab.exe"]==exe,"Executable is not the admitted frozen proof artifact")
    fields={"schema":plan["required_recipe_schema"],**plan.get("required_recipe_fields",{})}
    io.require(fields["schema"]==plan["required_recipe_schema"],"Conflicting expected recipe schemas")
    required_recipe={"fields":fields,"by_scenario":plan.get("required_recipe_fields_by_scenario",{}),
                     "oracle_revision":plan.get("expected_oracle_revision")}
    io.require(all(Path(p["path"]).resolve().parent==folder for p in runtime["runtime_dlls"].values()),"DLLs must be adjacent to the frozen executable")
    selected=set(roles or io.ROLES);io.require(selected<=set(io.ROLES),"Catapult/unknown roles excluded")
    jobs=[]
    for row in plan["jobs" if mode=="qualify" else "collect_jobs"]:
        io.verify(row["job"]);job,job_pin=snapshot(row["job"]["path"])
        if job["role"] not in selected or partition and job["partition"]!=partition:continue
        io.require(job["schema"]=="typed-growth-job-v1" and job["mode"]==mode and job["role"] in io.ROLES and not job.get("export_checkpoint",False),"Unsafe teacher mode/class/export")
        protocol.partition_cases(job["cases"],job["partition"])
        io.require(mode!="collect" or job["partition"]=="train","Collection admits TRAIN only")
        io.require(Path(job["assets"]).resolve()==Path(runtime["assets"]).resolve(),"Job uses different live frozen assets")
        study=Path(runtime["output_root"]).resolve();target=Path(job["output_directory"]).resolve()
        io.require(target.is_relative_to(study) and target!=study,"Native evidence must stay under managed growth study")
        item_pins=pins+[job_pin]
        if mode=="collect":
            io.require(oracle_receipts,"Collection requires explicit launcher-owned oracle receipt directory")
            matches=[]
            for candidate in Path(oracle_receipts).glob("*.json"):
                record,pin=snapshot(candidate)
                if record.get("schema")!="growth-teacher-complete-receipt-v1":continue
                original=record["definition"]["job"]
                if original["mode"]=="qualify" and all(original[k]==job[k] for k in ("role","partition","cases","assets")) and record["summary"]["fixture_qualification_passed"]:
                    io.require(record["definition"]["executable"]==exe,"Oracle proof belongs to a different executable")
                    for q in [*record["definition"]["input_pins"],record["native_result"],record["log"],record["process_identity"]]:io.verify(q)
                    io.require(record["definition"]["required_recipe"]==required_recipe,"Oracle proof belongs to another recipe revision")
                    actual=validate_teacher(io.read(record["native_result"]["path"]),original,record["process"]["exit_code"],required_recipe)
                    io.require(actual=={k:v for k,v in record["summary"].items() if k!="corpus"},"Oracle receipt summary changed")
                    matches.append(pin)
            io.require(len(matches)==1,"Collection requires one unambiguous solved exact-case oracle receipt")
            item_pins+=matches
        jobs.append({"schema":"growth-teacher-job-definition-v1","job":job,"input_pins":item_pins,"executable":exe,"required_recipe":required_recipe})
    io.require(jobs,"No selected jobs")
    output=Path(output).absolute();io.require(output.resolve().is_relative_to(Path(runtime["output_root"]).resolve()),"Launcher output stays in managed growth study")
    config={**runtime,"output_root":str(output),"workers":workers,"deadline_utc":plan["deadline_utc"]}
    return config,jobs,{"schema":"growth-teacher-admission-v1","plan":plan_pin,"runtime":runtime_pin,"mode":mode,"jobs":jobs,
                        "source_program_pins":[io.identity(Path(__file__)),io.identity(Path(runner.__file__)),io.identity(Path(io.__file__)),
                                               io.identity(Path(protocol.__file__)),io.identity(Path(__file__).with_name("qualification_bootstrap.py"))]}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("plan","runtime","output"):parser.add_argument("--"+name,required=True,type=Path)
    parser.add_argument("--workers",type=int,choices=(1,2,3),default=1);parser.add_argument("--roles",help="Comma-separated class IDs")
    parser.add_argument("--partition",choices=tuple(protocol.PARTITIONS));parser.add_argument("--oracle-receipts",type=Path)
    parser.add_argument("--execute",action="store_true");args=parser.parse_args()
    config,jobs,admission=prepare(args.plan,args.runtime,args.output,args.workers,[int(x) for x in args.roles.split(",")] if args.roles else None,args.partition,args.oracle_receipts)
    if not args.execute:
        print(json.dumps({"mode":"read-only-preflight","jobs":len(jobs),"teacher_mode":admission["mode"],"workers":args.workers,"native_launched":False},indent=2));return 0
    io.immutable_json(args.output/"admission.json",admission)
    for item in jobs:item["input_pins"]+=admission["source_program_pins"]
    # Admission contains the original definitions; executable source-program pins
    # are also independently verified before each launch and resume commit.
    engine=TeacherRunner(config)
    try:
        io.immutable_json(args.output/"invocations"/(f"{os.getpid()}-{uuid.uuid4().hex}.json"),
                          {"schema":"growth-teacher-invocation-v1","started_utc":io.now(),"pid":os.getpid(),"workers":args.workers,
                           "aggregate_native_cap":3,"qualify_physical_budget_bytes":3*io.GIB,"collect_physical_budget_bytes":4*io.GIB,
                           "physical_reserve_bytes":2*io.GIB,"admission":io.identity(args.output/"admission.json")})
        records=engine.run("teacher-"+admission["mode"],jobs)
        complete=len(records)==len(jobs);unsolved=sum(r["summary"]["completed_unsolved"] for r in records)
        result={"schema":"growth-teacher-batch-result-v1","state":"complete" if complete and not unsolved else "completed_unsolved" if complete else "wrapped",
                "mode":admission["mode"],"completed":len(records),"expected":len(jobs),"completed_unsolved":unsolved,"training_launched":False,
                "receipt_pins":[io.identity(args.output/"receipts"/(r["id"]+".json")) for r in sorted(records,key=lambda r:r["id"])]}
        io.save(args.output/"batch-result.json",result);print(json.dumps(result,indent=2));return 2 if unsolved else 0 if complete else 3
    except Exception as error:
        engine.abort.set();io.boundary_stop(args.output,config["control_root"],repr(error));raise

if __name__=="__main__":raise SystemExit(main())
