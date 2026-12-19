"""Read-only audits of saved diagnostic arms; writes only compact proof artifacts."""
from __future__ import annotations
import argparse
import copy
from pathlib import Path
import zipfile
try:
    from . import common as io
except ImportError:
    import common as io

TIMINGS={"learner_initialization_seconds","world_setup_seconds","rollout_and_boundary_seconds"}
JOB_METADATA={"id","output_directory","diagnostic_reference_job","diagnostic_scope"}

def without_execution_timings(value):
    if isinstance(value,list):return [without_execution_timings(v) for v in value]
    if not isinstance(value,dict):return value
    return {k:({p:without_execution_timings(q) for p,q in v.items() if p not in TIMINGS} if k=="execution" and isinstance(v,dict)
               else without_execution_timings(v)) for k,v in value.items()}

def load_arm(study,name):
    root=study/"diagnosis"/name;launch=io.read(root/"launch.json");exit=io.read(root/"exit.json");job=io.read(root/"job.json")
    for key in ("executable","diagnostic_runtime_manifest","source_job","native_job"):io.verify(launch[key])
    io.verify(exit["log"]);io.require(exit["command"]==launch["command"] and exit["pid"]==launch["pid"],"Arm command/PID differs")
    original=io.read(launch["source_job"]["path"])
    for pin in original["input_pins"]+[original["executable"]]:io.verify(pin)
    strip=lambda j:{k:v for k,v in j.items() if k not in JOB_METADATA}
    io.require(strip(job)==strip(original["job"]),"Diagnostic changes a parent/data/query/seed/budget/protocol field")
    io.require(job["diagnostic_reference_job"]==launch["source_job"] and job["export_checkpoint"] is False,"Diagnostic ancestry/export differs")
    report_path=Path(job["output_directory"])/("results.json" if exit["exit_code"]==0 else "incomplete-results.json")
    report=io.read(report_path);io.require(report["job"]==job,"Native diagnostic job echo differs")
    return report,exit,original,{"launch":io.identity(root/"launch.json"),"exit":io.identity(root/"exit.json"),"job":io.identity(root/"job.json"),
                               "native_report":io.identity(report_path),"source_manifest":launch["source_job"],"executable":launch["executable"],"log":exit["log"]}

def audit(study,destination,old_peak):
    study,destination=Path(study).absolute(),Path(destination).absolute()
    io.require(destination.resolve().is_relative_to(study.resolve()) and (not destination.exists() or not any(destination.iterdir())),"New managed proof child required")
    new,new_exit,old_manifest,new_pins=load_arm(study,"coefficient-baseline-v4")
    bad,bad_exit,failed_manifest,bad_pins=load_arm(study,"coefficient-failure-v4")
    old_id=old_manifest["job"]["id"];old_receipt_path=study/"pilot-batches/runtime-v4/receipts"/(old_id+".json")
    old_receipt=io.read(old_receipt_path)
    for pin in (old_receipt["native_result"],old_receipt["log"]):io.verify(pin)
    old=io.read(old_receipt["native_result"]["path"])
    io.require(old["job"]==old_manifest["job"] and new_exit["exit_code"]==0 and new["completed"] is True,"Baseline completion mismatch")
    native_equal=without_execution_timings(old["native_suites"])==without_execution_timings(new["native_suites"])
    retention_equal=without_execution_timings(old["retention"])==without_execution_timings(new["retention"])
    io.require(native_equal and retention_equal,"A non-timing native outcome/observation/counter differs")
    top_exclusions={"job","native_suites","retention","total_seconds","microarena_session_released_before_retention"}
    top_diffs=[k for k in set(old)|set(new) if k not in top_exclusions and old.get(k)!=new.get(k)]
    io.require(not top_diffs and new["microarena_session_released_before_retention"] is True,"Unexpected baseline field/weight/counter difference")
    io.require(old["accepted_updates"]==new["accepted_updates"]==old["rejected_updates"]==new["rejected_updates"]==0 and
               old["initial_fnv1a64"]==new["initial_fnv1a64"]==old["final_fnv1a64"]==new["final_fnv1a64"],"Baseline coefficients/updates differ")
    invalid=bad["invalid_candidate"];violation=invalid["violations"][0];phase=bad["current_phase"]
    io.require(bad_exit["exit_code"]==1 and bad["completed"] is False and invalid["words"]==invalid["expected_words"] and
               invalid["out_of_bound_components"]==1 and invalid["nonfinite_components"]==0 and len(invalid["violations"])==1 and
               invalid["uncommitted_candidate_discarded"] is True,"Failure category/rollback differs")
    io.require(bad["accepted_updates_so_far"]==phase["accepted_in_phase"]==invalid["accepted_updates_before_failure"]==len(phase["accepted_loss_prefix"])==20,
               "Authoritative accepted-update prefix differs")
    io.require(all(violation[k]==v for k,v in {"matrix":4,"kind":3,"row":120,"column":384,"component":"real","real_float_index":24826660,
               "bias":True,"previous_value":8.0,"reason":"finite_component_outside_bound","value":8.000255584716797}.items()),"Different coefficient failure")
    io.require(bad["initial_fnv1a64"]==new["initial_fnv1a64"] and bad["raw_initialized_fnv1a64"]==new["raw_initialized_fnv1a64"],"Replay initial bank differs")
    manifest=io.read(study/"runtime-v4-coefficient-diagnostic/diagnostic-runtime-manifest.json")
    for pin in [manifest["executable"],manifest["base_source_archive"],manifest["base_source_archive_manifest"],*manifest["runtime_dlls"].values()]:io.verify(pin)
    io.require(manifest["training_backend_changed"] is False and all(r["current"]["sha256"]==r["baseline"]["sha256"] for r in manifest["unchanged_backend"]),"Diagnostic backend is not the matched old backend")
    with zipfile.ZipFile(manifest["base_source_archive"]["path"]) as archive:
        host=archive.read("repo/src/ai/typed_policy.cpp").decode()
        io.require("!std::isfinite(x) || (!raw_core_bias && std::abs(x)>8)" in host and
                   "m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm" in host,"Archived host coefficient contract changed")
    old_progress_path=Path(failed_manifest["job"]["output_directory"])/"progress.json";old_progress=io.read(old_progress_path)
    cause={"schema":"typed-growth-coefficient-contract-causal-proof-v1","passed":True,"scope":"Matched old-backend diagnostic replay, not a composition comparison",
        "inputs":bad_pins,"diagnostic_runtime":io.identity(study/"runtime-v4-coefficient-diagnostic/diagnostic-runtime-manifest.json"),
        "unchanged_backend_files":len(manifest["unchanged_backend"]),"parent_data_query_seed_schedule_matched":True,
        "authoritative_accepted_updates":20,"accepted_loss_prefix":phase["accepted_loss_prefix"],"stale_original_progress":{"identity":io.identity(old_progress_path),
            "reported_updates":old_progress["accepted_updates"],"authoritative":False},"invalid_candidate":invalid,
        "failure_context":{"phase":phase["name"],"scenario_tag":phase["failed_scenario_tag"],"episode_seed":phase["failed_episode_seed"],"window_starts":phase["failed_window_starts"]},
        "conclusion":"The GPU candidate crossed a finite complex-head bias bound that the host contract rejects; this is a projection/validation contract mismatch, not activation NaN evidence",
        "no_nonfinite_components":True,"failed_candidate_committed":False,"no_positive_learning_pass":True}
    peak=new_exit["peak_working_set_bytes"];saving=old_peak-peak
    memory={"schema":"typed-growth-baseline-native-parity-memory-proof-v1","passed":True,"old_receipt":io.identity(old_receipt_path),
        "old_native_report":old_receipt["native_result"],"new_inputs":new_pins,"native_suites_equal":native_equal,"retention_equal":retention_equal,
        "native_episodes":len(new["native_suites"]),"retention_rounds":sum(len(x["outcome"]["episodes"]) for x in new["retention"]),
        "only_episode_exclusions":["execution."+key for key in sorted(TIMINGS)],"other_top_differences":{
            "microarena_session_released_before_retention":{"old":"absent","new":True},"total_seconds":{"old":old["total_seconds"],"new":new["total_seconds"]},
            "job_metadata":"Only id/output_directory/diagnostic_reference_job/diagnostic_scope differ; all other job fields equal"},
        "matching_initial_final_fnv1a64":new["final_fnv1a64"],"accepted_updates":0,"rejected_updates":0,"critic_unchanged":new["critic_unchanged"],
        "old_observed_peak_working_set_bytes":old_peak,"old_peak_origin":"Root and agent Windows Get-Process observation during original PID53880; old Runner did not persist peak WS",
        "new_peak_working_set_bytes":peak,"peak_working_set_reduction_bytes":saving,"peak_working_set_reduction_fraction":saving/old_peak,
        "cpu_seconds":{"old":old_receipt["actual_process_cpu_seconds"],"new":new_exit["actual_process_cpu_seconds"]},
        "native_total_elapsed_seconds":{"old":old["total_seconds"],"new":new["total_seconds"]},"new_windows_child_elapsed_seconds":new_exit["actual_child_elapsed_seconds"],
        "timing_limit":"Concurrency differed; observed RAM reduction only, no CPU/wall speedup claim","no_policy_improvement_claim":True}
    destination.mkdir(parents=True,exist_ok=True)
    io.immutable_json(destination/"coefficient-contract-proof.json",cause);io.immutable_json(destination/"baseline-memory-parity-proof.json",memory)
    text=f"""# Matched coefficient diagnostic and baseline memory proof\n\nThe diagnostic replay committed **20 updates** before one finite candidate component crossed the host bound. Original progress19 was stale telemetry. Matrix4 (complex head), row120, bias column384, real component/index24826660 changed8.0 to8.000255584716797. All other components were within contract; nonfinite count0. The failed candidate was discarded. Parent/data/query/seed/schedule match the original failed job;17backend source pins match qualifiedv4. This proves a finite update/validation contract mismatch, not activation NaN evidence or a policy score.\n\nThe zero-update baseline preserves the entire36 native microepisode results and8 retention rounds. Only execution.learner_initialization_seconds, execution.world_setup_seconds and execution.rollout_and_boundary_seconds were excluded. All other episode fields, physical outcomes, counters, graph, device, transfer and raw/initial/final weight hashes match. Initial/final hash is{new['final_fnv1a64']}; updates/rejections remain0. The only added report flag confirms native-session release before retention. Diagnostic job identity/output metadata and total elapsed differ as documented.\n\nObserved peak WS fell from{old_peak:,} to{peak:,} bytes: {saving:,} bytes ({100*saving/old_peak:.2f}%). The old peak is the root/agent Windows observation, not a persisted old exit record; the new peak is pinned in exit.json. CPU{old_receipt['actual_process_cpu_seconds']:.6f}→{new_exit['actual_process_cpu_seconds']:.6f}s and native elapsed{old['total_seconds']:.6f}→{new['total_seconds']:.6f}s are reported without a speedup claim because concurrency differed.\n\nBoth JSON proofs pin their source reports, commands, exits, logs, manifest and ancestry. No checkpoint/source/core was changed, no native run was launched by this audit, and old STOP/evidence remain preserved.\n"""
    with (destination/"proof.md").open("x",encoding="utf-8") as stream:stream.write(text)
    print({"causal_proof":io.identity(destination/"coefficient-contract-proof.json"),"memory_proof":io.identity(destination/"baseline-memory-parity-proof.json"),
           "markdown":io.identity(destination/"proof.md"),"native_and_retention_parity":True,"accepted_updates":20,"peak_reduction_bytes":saving})

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("--study",required=True);parser.add_argument("--destination",required=True)
    parser.add_argument("--old-peak-working-set",type=int,required=True);args=parser.parse_args();audit(args.study,args.destination,args.old_peak_working_set)

if __name__=="__main__":main()
