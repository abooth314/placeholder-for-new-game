"""Assemble bounded pilot-only admission, then reuse the ordinary growth Runner."""
from __future__ import annotations
import argparse
import copy
import json
from pathlib import Path
try:
    from . import common as io, controller, protocol, runner, search
    from . import run_teacher_batch as teacher
except ImportError:
    import common as io
    import controller, protocol, runner, search
    import run_teacher_batch as teacher

REPLAY_PROTOCOL="whole-episode-and-semantic-event-windows-v2; two16-row sequences per accepted update; fresh current-policy prefix memory"

def selected_jobs(definitions,roles,trial_pairs):
    return [row for role in roles for profile,budget in trial_pairs for row in definitions if row["job"]["role"]==role and
            row["pilot_profile"]==profile and row["pilot_updates"]==budget]

def matched_geometry(episodes,reference):
    for episode in episodes:
        key=(episode["split"],episode["scenario"],episode["seed"],episode["layout"])
        recipe=episode["physical_recipe"];value=(recipe["requested_geometry_fnv1a64"],recipe["admitted_geometry_fnv1a64"])
        io.require(key not in reference or reference[key]==value,"Six-class matched fixture geometry differs")
        reference[key]=value

def read_receipts(directory):
    output=[]
    for path in sorted(Path(directory).glob("*.json")):
        record,pin=teacher.snapshot(path)
        if record.get("schema")=="growth-teacher-complete-receipt-v1":output.append((record,pin))
    io.require(output,"No committed launcher-owned teacher receipts")
    return output

def verify_teacher(record,pin,exe,recipe,mode,role,cases,partition):
    job=record["definition"]["job"]
    io.require(record["state"]=="complete" and record["summary"]["fixture_qualification_passed"] is True and
               record["definition"]["executable"]==exe and record["definition"]["required_recipe"]==recipe and
               job["mode"]==mode and job["role"]==role and job["cases"]==cases and job["partition"]==partition,
               "Teacher/corpus evidence does not match the exact frozen pilot protocol")
    for q in [pin,*record["definition"]["input_pins"],record["native_result"],record["log"],record["process_identity"],record["executed_job"]]:io.verify(q)
    actual=teacher.validate_teacher(io.read(record["native_result"]["path"]),job,record["process"]["exit_code"],recipe)
    io.require(actual=={k:v for k,v in record["summary"].items() if k!="corpus"},"Committed teacher summary changed")
    return job

def choose(records,mode,role,cases,partition):
    matches=[(r,p) for r,p in records if r["definition"]["job"]["mode"]==mode and r["definition"]["job"]["role"]==role and
             r["definition"]["job"]["cases"]==cases and r["definition"]["job"]["partition"]==partition]
    io.require(len(matches)==1,"One unambiguous exact-case receipt is required per class/partition")
    return matches[0]

def prepare(plan_path,runtime_path,oracle_directory,corpus_directory,output,roles,profiles,updates,workers=2,allow_256=False):
    plan,plan_pin=teacher.snapshot(plan_path);runtime,runtime_pin=teacher.snapshot(runtime_path);output=Path(output).absolute()
    io.require(plan["schema"]=="activation-growth-positive-learning-pilot-plan-v1" and plan["graph"]=="d1-l1-d4","Pilot plan/graph only")
    io.require(plan.get("expected_replay_protocol")==REPLAY_PROTOCOL,"Pilot plan must explicitly bind the semantic replay treatment")
    io.require(Path(plan["required_runtime_config"]).resolve()==Path(runtime_path).resolve(),"Different runtime requires an explicit new pilot plan")
    io.require(set(roles)<=set(io.ROLES) and roles and len(roles)==len(set(roles)) and set(profiles)<=set(plan["profiles"]) and profiles,"Unknown or duplicated class/profile")
    io.require(updates and set(updates)<={0,128,256} and (256 not in updates or allow_256),"256 requires explicit conditional escalation; no arbitrary budgets")
    io.require(workers in (1,2,3),"Aggregate maximum3 native processes")
    io.require(getattr(protocol,"SEMANTIC_REPLAY_PROTOCOL",None)==REPLAY_PROTOCOL,"Explicit semantic-replay-v2 protocol compatibility is required before pilots")
    study=Path(runtime["output_root"]).resolve();io.require(output.resolve().is_relative_to(study) and output.resolve()!=study,"Pilot output stays in managed growth study")
    exe=runtime["executable"];io.verify(exe);io.verify(runtime["freeze_manifest"])
    frozen=io.read(runtime["freeze_manifest"]["path"])
    io.require(frozen["passed"] is True and frozen["executables"]["curved_typed_growth_lab.exe"]==exe,"Frozen executable qualification mismatch")
    math_pin=frozen["provenance"]["qualification-results.json"];io.verify(math_pin);math=io.read(math_pin["path"])
    required={"cpu-ctest","codec","growth-gpu","legacy-gpu","readout-features"}
    steps={row["name"]:row for row in math["steps"]}
    io.require(math["passed"] is True and math["state"]=="complete" and required<=set(steps) and
               all(steps[k]["state"]=="complete" and steps[k]["exit_code"]==0 for k in required),"Actual passed numeric/ABI/readout qualification required")
    programs=[io.identity(Path(__file__)),io.identity(Path(protocol.__file__)),io.identity(Path(runner.__file__)),io.identity(Path(io.__file__)),
              io.identity(Path(controller.__file__)),io.identity(Path(teacher.__file__))]
    pins=[plan_pin,runtime_pin,runtime["freeze_manifest"],math_pin,*runtime["source_pins"],*runtime["runtime_dlls"].values(),*programs]
    for p in pins:io.verify(p)
    parent_path=Path(runtime["output_root"])/"parents/qualified-parents.json";parents_doc,parent_pin=teacher.snapshot(parent_path)
    io.require(parents_doc["passed"] is True and set(parents_doc["classes"])=={str(r) for r in io.ROLES},"Six independent class source-bank proofs required")
    pins.append(parent_pin);parents={}
    for role in io.ROLES:
        parent=parents_doc["classes"][str(role)];bank=parent["checkpoint"]
        receipt=io.identity(Path(bank["path"]).parent/"results.json");io.verify(bank)
        native=io.read(receipt["path"])["results"][0]
        io.require(native["class"]==role and native["final_hash"]==parent["final_fnv1a64"] and Path(bank["path"]).resolve().drive.lower()=="c:","Parent role/hash/C state differs")
        parents[str(role)]={"role":role,"checkpoint":bank,"receipt":receipt}
    corpus_plan,corpus_plan_pin=teacher.snapshot(Path(plan_path).parent/"corpus-plan.json");pins.append(corpus_plan_pin)
    oracle_records=read_receipts(oracle_directory);collected=read_receipts(corpus_directory)
    recipe={"fields":{"schema":plan["required_recipe_schema"],**plan.get("required_recipe_fields",{})},
            "by_scenario":plan.get("required_recipe_fields_by_scenario",{}),"oracle_revision":plan.get("expected_oracle_revision")}
    parts={"train":{"corpora_by_role":{}},"selection":{"cases_by_role":{}},"final-holdout":{"cases_by_role":{}}}
    qualified=[];geometry={}
    for role in io.ROLES:
        templates=[row for row in plan["jobs"] if row["role"]==role and row["profile"]=="linear-control" and row["updates"]==0]
        io.require(len(templates)==1,"Exact raw zero-update baseline specification missing")
        io.verify(templates[0]["template"]);template=io.read(templates[0]["template"]["path"])["native_job"];selection=template["cases"]
        collection_spec=next(row for row in corpus_plan["collect_jobs"] if row["role"]==role)
        io.verify(collection_spec["job"]);train=io.read(collection_spec["job"]["path"])["cases"]
        for cases,partition in ((train,"train"),(selection,"selection")):
            record,pin=choose(oracle_records,"qualify",role,cases,partition);verify_teacher(record,pin,exe,recipe,"qualify",role,cases,partition);pins.append(pin)
            matched_geometry(record["summary"]["episodes"],geometry)
            qualified += [{"scenario":c["scenario"],"role_index":role,"seed":c["seed"],"layout":c["layout"],"split":partition,"oracle_passed":True,"failure_reasons":[]} for c in cases]
        record,pin=choose(collected,"collect",role,train,"train");job=verify_teacher(record,pin,exe,recipe,"collect",role,train,"train")
        matched_geometry(record["summary"]["episodes"],geometry)
        corpus=teacher.corpus_identity(job,record["summary"])
        io.require(corpus==record["summary"]["corpus"],"Collected binary/ABI/frame identity changed")
        parts["train"]["corpora_by_role"][str(role)]=[{"binary":corpus["binary"],"metadata":corpus["metadata"]}]
        protocol.training_corpora(parts["train"]["corpora_by_role"][str(role)],role)
        parts["selection"]["cases_by_role"][str(role)]=selection
        pins += [pin,corpus["metadata"]]
    retention=controller.original_retention_corpora(parents_doc)
    for pools in retention.values():
        for pool in pools:
            for pin in pool.values():io.verify(pin)
    qualification={"schema":"typed-growth-qualification-v1","passed":True,"scope":"Pilot-only math and exact teacher fixtures; no positive-learning sweep pass",
        "executable_sha256":exe["sha256"],"supported_graphs":["d1-l1-d4"],"checks":{k:True for k in protocol.MATH_CHECKS},
        "learning_pilot":{"passed":False,"exemption":"Explicit pilot_job=True only; never usable for a sweep"},"qualified_cases":qualified,
        "evidence":pins,"expected_oracle_revision":plan.get("expected_oracle_revision"),"expected_replay_protocol":REPLAY_PROTOCOL,
        "final_holdout_used":False,"parent_proofs":parent_pin}
    config={**runtime,"output_root":str(output),"deadline_utc":plan["deadline_utc"],"partitions":parts,"retention_corpora_by_role":retention,
        "pilot_job":True,"activation_treatment_layers":["D4"],"expected_replay_protocol":REPLAY_PROTOCOL,"workers":workers,
        "qualification":{"path":str(output/"pilot-only-qualification.json")},"replay_seed":0,"seed":836031}
    # Qualification is previewed in memory; default preflight writes no files.
    return config,qualification,parents,plan,pins

def build_definitions(config,parents,plan,roles,profiles,updates):
    definitions=[]
    for profile in profiles:
        counts=plan["profiles"][profile];candidate={"graph":"d1-l1-d4","dense_counts":counts,"id":search.candidate_id("d1-l1-d4",counts)}
        for role in roles:
            for budget in updates:
                current=copy.deepcopy(config)
                current.update(schedule=[{"name":"adapt-heads","updates":budget//4,"freeze_dense1":True},
                                         {"name":"joint","updates":3*budget//4,"freeze_dense1":False}],fit_readouts=budget>0,
                               retention={"episodes":4,"seed":25414101,"scenarios":["foundation","contacts"],"focus_routing":"none"})
                job=protocol.build_job(current,candidate,role,parents[str(role)],phase="train" if budget else "evaluate",export=False,suffix=f"-pilot-u{budget}")
                if budget:io.require(job.get("expected_replay_protocol")==REPLAY_PROTOCOL,"Shared protocol needs explicit semantic-replay-v2 compatibility before pilots")
                input_pins=[current["qualification"],*current["source_pins"],parents[str(role)]["checkpoint"],parents[str(role)]["receipt"]]
                input_pins += io.read(current["qualification"]["path"])["evidence"]
                if budget:
                    for pool in current["partitions"]["train"]["corpora_by_role"][str(role)]:input_pins += [pool["binary"],pool["metadata"]]
                    for pool in current["retention_corpora_by_role"][str(role)]:input_pins += [pool["binary"],pool["metadata"]]
                definitions.append({"schema":"growth-run-manifest-v1","job":job,"input_pins":input_pins,"executable":current["executable"],
                    "candidate_id":candidate["id"],"parent_context":io.object_hash(parents),"replication_context":controller.replication_context("d1-l1-d4",parents,current),
                    "pilot_profile":profile,"pilot_updates":budget,"learning_gate_waived_for_sweeps":False})
    return definitions

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("plan","runtime","oracle-receipts","corpus-receipts","output"):parser.add_argument("--"+name,required=True,type=Path)
    parser.add_argument("--roles",default="0,1,2,3,5,6");parser.add_argument("--profiles",default="linear-control,five-way-mix")
    parser.add_argument("--updates",default="0,128");parser.add_argument("--workers",type=int,choices=(1,2,3),default=2)
    parser.add_argument("--trials",help="Explicit profile:update pairs, e.g linear-control:0,linear-control:128,five-way-mix:128")
    parser.add_argument("--allow-256",action="store_true");parser.add_argument("--execute",action="store_true");args=parser.parse_args()
    roles=[int(x) for x in args.roles.split(",")];profiles=args.profiles.split(",");updates=[int(x) for x in args.updates.split(",")]
    pairs=[(profile,budget) for profile in profiles for budget in updates]
    if args.trials:
        pairs=[(part.rsplit(":",1)[0],int(part.rsplit(":",1)[1])) for part in args.trials.split(",")]
        profiles=list(dict.fromkeys(profile for profile,_ in pairs));updates=list(dict.fromkeys(budget for _,budget in pairs))
    io.require(len(pairs)==len(set(pairs)),"Duplicate pilot trials")
    config,qualification,parents,plan,pins=prepare(args.plan,args.runtime,args.oracle_receipts,args.corpus_receipts,args.output,roles,profiles,updates,args.workers,args.allow_256)
    if not args.execute:
        print(json.dumps({"mode":"read-only-pilot-preflight","jobs":len(roles)*len(pairs),"roles":roles,"profiles":profiles,
            "updates":updates,"pilot_math_fixtures_passed":True,"learning_pilot_passed":False,"sweep_admitted":False,"native_launched":False},indent=2));return 0
    io.immutable_json(args.output/"pilot-only-qualification.json",qualification);config["qualification"]=io.identity(args.output/"pilot-only-qualification.json")
    universe=build_definitions(config,parents,plan,list(io.ROLES),list(plan["profiles"]),[0,128,256])
    io.immutable_json(args.output/"pilot-admission.json",{"schema":"growth-pilot-admission-v1","qualification":config["qualification"],"jobs":universe,
        "conditional256_requires_explicit_flag":True,"pilot_only":True,"sweep_admitted":False,"source_state_unchanged":True})
    definitions=selected_jobs(universe,roles,pairs)
    allowance=plan.get("pilot_physical_budget_gib",5);reserve=plan.get("physical_reserve_gib",2)
    io.require(type(allowance) is int and 4<=allowance<=8 and type(reserve) is int and reserve>=2,"Explicit conservative pilot physical policy required")
    available=teacher.physical_available();effective=min(args.workers,max(1,int((available-reserve*io.GIB)//(allowance*io.GIB))))
    io.require(available>=(allowance+reserve)*io.GIB,"Wait for the declared pilot physical allowance plus reserve before starting")
    config["workers"]=effective
    engine=runner.Runner(config)
    try:
        records=engine.run("pilot",definitions)
        result={"schema":"growth-pilot-batch-result-v1","complete":len(records)==len(definitions),"completed":len(records),"expected":len(definitions),
            "effective_workers":effective,"native_policy_failures_are_measured_results":True,"learning_pilot_passed":False,"sweep_admitted":False,
            "pilot_physical_budget_gib":allowance,"physical_reserve_gib":reserve,
            "records":[{"id":r["id"],"accepted_updates":r["summary"]["accepted_gpu_updates"],"native_suites":r["summary"]["native_suites"],
                        "actual_delivered":r["summary"]["delivered_training_label_coverage"],"receipt":runner.receipt_reference(r,args.output)} for r in records]}
        io.save(args.output/"pilot-results.json",result);print(json.dumps({k:v for k,v in result.items() if k!="records"},indent=2));return 0 if result["complete"] else 3
    except Exception as error:
        engine.abort.set();io.boundary_stop(args.output,config["control_root"],repr(error));raise

if __name__=="__main__":raise SystemExit(main())
