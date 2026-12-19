"""Prepare versioned pending oracle/corpus/pilot/controller files; never launch."""
from __future__ import annotations
import argparse
import copy
from pathlib import Path
try:
    from . import common as io, controller, protocol, search
except ImportError:
    import common as io
    import controller, protocol, search

SCENARIOS = ((0,"mount-long"),(1,"mount-near"),(3,"navigation-route"),(4,"capture"),(5,"capture-bait"),
             (6,"goal-allocation"),(7,"focus-support"),(8,"cover-reacquire"),(9,"defend-post"))
DEADLINE = "2026-11-22T16:08:40Z"

def case_bank(partition, confirmation=False):
    namespace = protocol.PARTITIONS[partition]; output = []
    for scenario_id, scenario in SCENARIOS:
        for quadrant in range(4):
            layout = 4*namespace+quadrant
            low = 170003 + scenario_id*100003 + quadrant*1009 + namespace*17011 + int(confirmation)*10000019
            output.append({"scenario": scenario, "seed": (namespace << 30) | low, "layout": layout, "horizon_seconds": 24})
    protocol.partition_cases(output,partition)
    return output

def case_definitions():
    output = []
    for _,name in SCENARIOS:
        if name in ("mount-long","mount-near","navigation-route"): performance={"kind":"remaining_time_fraction","path":"physical.arrival_seconds"}
        elif name in ("capture","capture-bait","goal-allocation"): performance={"kind":"remaining_time_fraction","path":"physical.capture_seconds"}
        elif name == "defend-post": performance={"kind":"remaining_time_fraction","path":"physical.defense_seconds"}
        else: performance={"kind":"metric","path":"physical.damage_after_reacquisition" if name == "cover-reacquire" else "physical.hostile_applied_damage"}
        row={"id":name,"roles":list(io.ROLES),"success_floor":.5,"required":True,"performance":performance}
        if name == "focus-support": row["role_performance"]={"2":{"kind":"metric","path":"physical.effective_healing"}}
        if name == "goal-allocation": row["scope"]="Owned covered post versus unowned goal only; not general multi-agent allocation"
        output.append(row)
    for name in ("foundation","contacts"):
        output.append({"id":"retention/"+name,"roles":list(io.ROLES),"required":True,"success_floor":.5,
                       "performance":{"kind":"metric","path":"native committed hostile damage per round"},
                       "role_performance":{"2":{"kind":"metric","path":"effective healing per round"}} if name=="contacts" else {},
                       "scope":"Matched raw-input retention protocol; canonical source diagnostic kept separate"})
    return output

def prepare(repo, destination, recipe_label="recipe-v2", runtime_version="runtime-v2", recipe_overrides=None, oracle_revision=None, expected_replay_protocol=None, pilot_memory_gib=None):
    repo, destination = Path(repo).absolute(), Path(destination).absolute()
    study = repo / "out/activation-growth-study-20261122"
    io.require(all(name and all(c.isalnum() or c=="-" for c in name) for name in (recipe_label,runtime_version)),"Version labels cannot escape their managed directories")
    recipe_overrides=copy.deepcopy(recipe_overrides or {})
    io.require(destination.resolve().is_relative_to(study.resolve()) and destination.resolve()!=study.resolve() and
               (not destination.exists() or not any(destination.iterdir())), "Prepare a new managed child; never overwrite an admitted plan")
    destination.mkdir(parents=True,exist_ok=True)
    parents_path = study/"parents/qualified-parents.json"; parents = io.read(parents_path)
    io.require(parents["passed"] and set(parents["classes"]) == {str(r) for r in io.ROLES}, "Six reproduced source banks required")
    retention = controller.original_retention_corpora(parents)
    # The native assets root is the original runtime, not the overnight bank directory.
    runtime_root = Path(io.read(study/"runtime-v1/runtime-config.json")["runtime_root"])
    runtime_config = study/runtime_version/"runtime-config.json"
    state_root = io.read(study/"runtime-v1/runtime-config.json")["state_root"]
    primary = {p:case_bank(p) for p in protocol.PARTITIONS}
    reserved = {p:case_bank(p,True) for p in protocol.PARTITIONS}
    all_new_seeds = {c["seed"] for bank in (*primary.values(),*reserved.values()) for c in bank}
    retained_seeds = set()
    for role in io.ROLES:
        for pool in retention[str(role)]:
            io.verify(pool["binary"]); io.verify(pool["metadata"])
            rows=io.read(pool["metadata"]["path"])["episode_rows"][:4]
            io.require(len(rows)==4 and all(r["split"]=="train" and r["role"]==role for r in rows), "Original retention TRAIN selection differs")
            retained_seeds.update(row["seed"] for row in rows)
    io.require(not all_new_seeds & retained_seeds, "New physical fixtures overlap old retention TRAIN seeds")
    native_jobs=[]
    for partition,cases in primary.items():
        for role in io.ROLES:
            group="final-teacher-fixtures" if partition=="final-holdout" else "oracle-fixtures"
            job={"schema":"typed-growth-job-v1","id":f"{recipe_label}-oracle-{partition}-r{role}","mode":"qualify","assets":str(runtime_root/"assets"),
                 "role":role,"partition":partition,"cases":copy.deepcopy(cases),
                 "output_directory":str(study/group/recipe_label/partition/f"r{role}")}
            path=destination/"oracle-jobs"/(job["id"]+".json"); io.immutable_json(path,job)
            native_jobs.append({"job":io.identity(path),"mode":"qualify","role":role,"partition":partition,"expected_cases":36,
                               "teacher_final_labels_enter_training":False})
    collection=[]
    for role in io.ROLES:
        output=study/"corpora"/recipe_label/"train"/f"r{role}"
        job={"schema":"typed-growth-job-v1","id":f"{recipe_label}-collect-train-r{role}","mode":"collect","assets":str(runtime_root/"assets"),
             "role":role,"partition":"train","cases":copy.deepcopy(primary["train"]),"output_directory":str(output)}
        path=destination/"collect-jobs"/(job["id"]+".json");io.immutable_json(path,job)
        collection.append({"role":role,"job":io.identity(path),"binary_path":str(output/"corpus.bin"),"metadata_path":str(output/"corpus.json"),
                           "result_path":str(output/"results.json"),"required_oracle_result":str(study/"oracle-fixtures"/recipe_label/"train"/f"r{role}"/"results.json")})
    common={"prepared_only":True,"native_launches":0,"workers":3,"aggregate_native_cap_including_helpers":3,"deadline_utc":DEADLINE,
            "pending_runtime_config":str(runtime_config),"required_runtime_config":str(runtime_config),"required_recipe_schema":"typed-microarena-physical-v2",
            "required_recipe_fields_by_scenario":recipe_overrides,"recipe_label":recipe_label,
            "expected_oracle_revision":oracle_revision,
            "runtime_v1_is_historical_only":True,"physical_recipe_excludes_role":True}
    oracle={**common,"schema":"activation-growth-oracle-plan-v1","jobs":native_jobs,"cases_per_role_partition":36,
            "required_exit_semantics":{"0":"completed solved fixture","2":"completed unsolved fixture; preserve metrics; block collection/sweep",
                                       "1":"infrastructure/admission failure; preserve incomplete results and traceback; never policy zero"},
            "required_result_fields":["completed","fixture_qualification_passed","teacher_episodes"],
            "validation":["exact binary SHA; role/scenario/seed/layout/partition/horizon","teacher=true; accepted/rejected updates0; recurrent continuity0",
                          "physical_recipe schema/hashes/admission.passed; oracle physical outcomes passed",
                          "requested/admitted recipe hashes agree across six roles for each matched fixture; preserve radius-specific admission checks",
                          "qualify publishes metadata only; no training corpus"],
            "initial_yaw_contract":{"layout_mod4_bases_radians":[0,1.5707963267948966,-1.5707963267948966,3.141592653589793],"seed_jitter_bound":.5},
            "reserved_confirmation_cases":reserved,"final_teacher_proof_is_not_nn_selection":True}
    io.immutable_json(destination/"oracle-plan.json",oracle)
    corpus={**common,"schema":"activation-growth-corpus-plan-preparation-v1","collect_jobs":collection,"new_micro_episodes_per_role":36,
            "original_train_episodes_per_role":16,"combined_train_episodes_per_role":52,"retention_corpora_by_role":retention,
            "pending_ready_manifest":str(destination/"corpus-ready.json"),"no_final_labels_in_training_or_readout_fit":True,
            "finalization":[f"All exact TRAIN oracle cases pass on the same frozen {runtime_version} SHA","collect then validate every metadata episode and payload SHA/FNV/ABI",
                            "Fill binary/metadata byte+SHA pins; never use pending/null pins as admission","Selection/final cases are specs only, never corpora in TRAIN readers"],
            "estimated_new_train_frames_per_role":36*240,"estimated_micro_corpus_bytes_all_six_at_prior_frame_abi":36*240*25176*6,
            "size_estimate_is_not_a_new_abi_qualification":True}
    io.immutable_json(destination/"corpus-plan.json",corpus)
    ready_template={"schema":"activation-growth-corpus-ready-v1","prepared_only":True,"partitions":{
        "train":{"corpora_by_role":{str(row["role"]):[{"binary":{"path":row["binary_path"],"bytes":None,"sha256":None},
                                                       "metadata":{"path":row["metadata_path"],"bytes":None,"sha256":None}}] for row in collection}},
        **{p:{"cases_by_role":{str(r):copy.deepcopy(primary[p]) for r in io.ROLES}} for p in ("selection","final-holdout")}},
        "retention_corpora_by_role":retention,"case_definitions":case_definitions(),"training_labels_from_final_holdout":False}
    io.immutable_json(destination/"corpus-ready.template.json",ready_template)
    recipes={g:{"schedule":[{"name":"adapt-heads" if i==0 else "adapt-new","updates":32,"freeze_dense1":True},
                            {"name":"joint","updates":96,"freeze_dense1":False}],"fit_readouts":True,"readout_max_rows":640} for i,g in enumerate(search.GRAPHS)}
    controller_plan={"schema":"activation-growth-controller-plan-v1","prepared_only":True,"output_root":str(study/("search-"+recipe_label)),
        "control_root":str(repo/"out/archer-moving-lab-20261121"),"deadline_utc":DEADLINE,"workers":3,"runtime_config":str(runtime_config),
        "corpus_plan":str(destination/"corpus-ready.json"),"qualification_by_graph":{g:str(destination/"qualifications"/(g+"-qualified.json")) for g in search.GRAPHS},
        "parents_qualified":str(parents_path),"recipes":recipes,"local_budget":4,"joint_budget":4,"retain_original_aim_corpora":True,
        "replay_seed":0,"seed":836031,"joint_layers":["D2","D3","D4"],"joint_recipe":recipes[list(search.GRAPHS)[-1]],
        "allow_dense1_joint_treatment":False,"schedule_status":"Proposed128-update recipe; admit only after measured all-class pilot/ETA",
        "required_recipe_schema":"typed-microarena-physical-v2","required_recipe_fields_by_scenario":recipe_overrides,
        "expected_oracle_revision":oracle_revision,
        "do_not_launch_until":[f"qualified frozen {runtime_version}","all exact fixture proofs","verified TRAIN corpus and source parents","native positive-learning/retention pilot for all six roles"]}
    profiles={"linear-control":{"D1":list(search.DENSE1),"D4":[0,0,0,0,384]},
              "five-way-mix":{"D1":list(search.DENSE1),"D4":[96,96,96,48,48]}}
    pilot_jobs=[]
    for profile,counts in profiles.items():
        candidate={"id":search.candidate_id("d1-l1-d4",counts),"graph":"d1-l1-d4","dense_counts":counts}
        for role in io.ROLES:
            parent=parents["classes"][str(role)]; parent_receipt=Path(parent["checkpoint"]["path"]).parent/"results.json"
            for budget in (0,128,256):
                phase="evaluate" if budget==0 else "train"; name=f"{recipe_label}-pilot-{profile}-r{role}-u{budget}"
                native={"schema":"typed-growth-job-v1","id":name,"mode":phase,"assets":str(runtime_root/"assets"),"role":role,
                    "graph":"d1-l1-d4","dense_counts":counts,"activation_treatment_layers":["D4"],"seed":836031,"replay_seed":0,
                    "parent_checkpoint":parent["checkpoint"]["path"],"parent_receipt":str(parent_receipt),"allow_fresh_diagnostic":False,
                    "partition":"selection","cases":copy.deepcopy(primary["selection"]),"output_directory":str(study/"pilots"/recipe_label/name),
                    "export_checkpoint":False,"runtime_root":str(runtime_root),"state_directory":str(protocol.checkpoint_location(state_root,name)[0]),
                    "qualification":str(destination/"qualifications/g1-math-and-fixtures.json"),
                    "retention":{"episodes":4,"seed":25414101,"scenarios":["foundation","contacts"],"focus_routing":"none"}}
                if budget:
                    native.update(corpora=[collection[list(io.ROLES).index(role)]["binary_path"]],
                                  retention_corpora=[{"path":p["binary"]["path"],"metadata":p["metadata"]["path"]} for p in retention[str(role)]],
                                  schedule=[{"name":"adapt-heads","updates":budget//4,"freeze_dense1":True},
                                            {"name":"joint","updates":3*budget//4,"freeze_dense1":False}],fit_readouts=True,readout_max_rows=640)
                envelope={"schema":"activation-growth-pilot-job-template-v1","prepared_only":True,"candidate":candidate,"native_job":native,
                          "required_runtime_config":str(runtime_config),"source_parent_pin":parent["checkpoint"],"source_parent_receipt":io.identity(parent_receipt),
                          "conditional_escalation_only":budget==256,"never_a_new_initialization_replicate":True}
                path=destination/"pilot-job-templates"/(name+".template.json");io.immutable_json(path,envelope)
                pilot_jobs.append({"profile":profile,"role":role,"updates":budget,"template":io.identity(path),"conditional":budget==256})
    for role in io.ROLES:
        original=next(row for row in pilot_jobs if row["profile"]=="linear-control" and row["role"]==role and row["updates"]==0)
        envelope=io.read(original["template"]["path"]);name=f"{recipe_label}-pilot-source-canonical-r{role}-u0"
        envelope["native_job"].update(id=name,cases=[],output_directory=str(study/"pilots"/recipe_label/"source-canonical"/f"r{role}"))
        envelope["native_job"]["retention"].update(episodes=8,focus_routing="canonical")
        envelope["native_job"]["state_directory"]=str(protocol.checkpoint_location(state_root,name)[0])
        envelope["diagnostic_only"]=True;envelope["enters_main_selection"]=False
        path=destination/"pilot-job-templates"/(name+".template.json");io.immutable_json(path,envelope)
        pilot_jobs.append({"profile":"source-canonical-diagnostic","role":role,"updates":0,"template":io.identity(path),"conditional":False,
                           "enters_main_selection":False})
    pilot={**common,"schema":"activation-growth-positive-learning-pilot-plan-v1","graph":"d1-l1-d4","profiles":profiles,"jobs":pilot_jobs,
        "initial_execution_order":["zero-update raw-input baselines for both profiles/all6 roles","separate canonical-focus source/identity diagnostic; never rank as main input route",
                                   "128 actual updates for both profiles/all6 roles","audit native gains, retention, eligible/delivered labels, time/resources",
                                   "256 only if required by learning evidence and measured deadline headroom; otherwise preserve failure and stop"],
        "required_exposure":{"combined_train_episodes":52,"micro_scenario_tags":[i for i,_ in SCENARIOS],"original_pool_tags":[1000,1001,1002,1003],
            "use_actual_delivered_not_available_coverage":True,"delivered_rows_by_budget":{"128":4096,"256":8192},"distinct_rows_report_required":True,
            "eligible_and_positive_request_coverage_required_for_scored_capabilities":True,"large_signed_yaw_pitch_exposure_inspected":True},
        "proposed_admission":{"all12_profile_role_trials_must_be_measured":True,"common_profile_must_show_positive_native_learning_for_all6":True,
            "per_role_net_new_native_successes_over_matching_zero_update_baseline_min":2,"per_role_improved_micro_scenarios_min":2,
            "per_task_success_loss_tolerance_of4":1,"retention_no_regression_against_raw_linear_source_baseline":True,
            "readout_feature_provenance_and_convergence_required":True,"zero_rejected_updates_frozen_critic_recurrent_continuity_required":True,
            "actual_optimizer_and_phase_counts_required":True,"lower_loss_alone_never_passes":True,"thresholds_are_proposed_until_pilot_review":True},
        "staged_unfreeze":{"adapt":"Parent encoder frozen while new layers/readouts adapt","joint":"All policy matrices trainable; Dense1 activation counts remain fixed",
                           "parent_checkpoints_remain_unmodified":True},
        "diagnostics":{"activation_phase_magnitude_zero_fraction_and_feature_scale_required":True,
                       "available_label_coverage_is_not_delivered_coverage":True,"inspect_eligible_and_positive_labels_before_attributing_policy_failure":True},
        "eta_gate":{"use_actual_wall_cpu_gpu_readout_native_timings":True,"maximum_total_runtime_deadline":DEADLINE,
            "finish_active_bounded_jobs_then_wrap":True,"never_auto_reduce_cases_updates_or_replace_seeds":True},
        "final_holdout_used":False,"independent_initialization_claimed":False,"paired_replay_confirmation_reserved_seeds":[370031,470031]}
    if expected_replay_protocol is not None:
        io.require(expected_replay_protocol in (protocol.LEGACY_REPLAY_PROTOCOL,protocol.SEMANTIC_REPLAY_PROTOCOL),"Explicit supported replay protocol required")
        pilot["expected_replay_protocol"]=expected_replay_protocol
        controller_plan["expected_replay_protocol"]=expected_replay_protocol
    if pilot_memory_gib is not None:
        io.require(type(pilot_memory_gib) is int and 4<=pilot_memory_gib<=8,"Explicit conservative pilot physical allowance required")
        pilot["pilot_physical_budget_gib"]=pilot_memory_gib
        pilot["physical_reserve_gib"]=2
    io.immutable_json(destination/"controller-plan.json",controller_plan)
    io.immutable_json(destination/"pilot-plan.json",pilot)
    expected_cases=[{"scenario":c["scenario"],"role_index":r,"seed":c["seed"],"layout":c["layout"],"split":p,
                     "oracle_passed":False,"failure_reasons":["Pending exact native qualification"]} for p,bank in primary.items() for r in io.ROLES for c in bank]
    for graph in search.GRAPHS:
        template={"schema":"typed-growth-qualification-v1","passed":False,"executable_sha256":None,"supported_graphs":[graph],
                  "checks":{name:False for name in protocol.MATH_CHECKS},"learning_pilot":{"passed":False,"required_roles":list(io.ROLES),
                  "plan":str(destination/"pilot-plan.json"),"native_improvement_required":True},"qualified_cases":expected_cases,"evidence":[],
                  "pending_qualified_destination":controller_plan["qualification_by_graph"][graph],"final_teacher_fixtures_are_not_nn_holdout_scores":True,
                  "required_recipe_schema":"typed-microarena-physical-v2","required_recipe_fields_by_scenario":recipe_overrides}
        template["expected_oracle_revision"]=oracle_revision
        io.immutable_json(destination/"qualification-templates"/(graph+".template.json"),template)
    summary={**common,"schema":"activation-growth-prepared-plans-v1","ready_for_review":True,"ready_for_execution":False,
        "parents":io.identity(parents_path),"oracle_jobs":18,"collect_jobs":6,"pilot_job_templates":42,"primary_cases_per_role_partition":36,
        "paths":{name:io.identity(destination/name) for name in ("oracle-plan.json","corpus-plan.json","corpus-ready.template.json","pilot-plan.json","controller-plan.json")},
        "native_source_status":f"{recipe_label} source ready; frozen {runtime_version} native/recipe/replay qualification pending root",
        "generator":io.identity(Path(__file__)),"no_existing_study_mutated":True}
    io.immutable_json(destination/"prepared-plans.json",summary)
    print({"prepared":str(destination),"oracle_jobs":18,"collect_jobs":6,"pilot_templates":42,"ready_for_execution":False,"native_launches":0})

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("--repo",required=True);parser.add_argument("--destination",required=True)
    parser.add_argument("--recipe-label",default="recipe-v2");parser.add_argument("--runtime-version",default="runtime-v2")
    parser.add_argument("--cover-schema",help="Explicit confirmed CoverReacquire schema; all other cases retain physical-v2")
    parser.add_argument("--oracle-revision",help="Exact global episode metric oracle_revision; omission accepts only legacy untagged reports")
    parser.add_argument("--expected-replay-protocol",help="Explicit bounded GPU replay treatment for pilot/controller")
    parser.add_argument("--pilot-memory-gib",type=int,help="Explicit conservative per-pilot physical allowance (4..8GiB), plus2GiB reserve")
    args=parser.parse_args();prepare(args.repo,args.destination,args.recipe_label,args.runtime_version,
                                   {"cover-reacquire":{"schema":args.cover_schema}} if args.cover_schema else {},args.oracle_revision,args.expected_replay_protocol,args.pilot_memory_gib)

if __name__=="__main__":main()
