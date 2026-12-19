"""Standalone qualified growth/search controller. No app heartbeat is created."""
from __future__ import annotations
import argparse
import copy
import datetime as dt
import json
from pathlib import Path
import statistics
import threading
import time
try:
    from . import common as io, protocol, runner, scoring, search
except ImportError:
    import common as io
    import protocol, runner, scoring, search

def at_path(value, dotted):
    for part in dotted.split("."): value = value[part]
    return value

def replication_context(graph, parents, config):
    """Keep paired replay orders separate; neither implies fresh parent weights."""
    identity = {"parents": parents, "new_coefficient_seed": config["seed"], "replay_seed": protocol.replay_seed(config),
                "executable": config["executable"], "training_corpora": config["partitions"]["train"]["corpora_by_role"],
                "retention_corpora": config.get("retention_corpora_by_role", {}), "schedule": config.get("schedule", []),
                "selection_cases": config["partitions"]["selection"]["cases_by_role"], "retention": config.get("retention"),
                "readouts": {"fit": config.get("fit_readouts", True), "max_rows": config.get("readout_max_rows", 640)}}
    return graph + ":" + io.object_hash(identity)

def optimization_order_pair(config, seeds):
    """Prepare paired configs only; caller retains the normal qualification gate."""
    io.require(len(seeds) == 2 and seeds[0] != seeds[1], "Optimization-order confirmation requires two distinct replay seeds")
    output = []
    for value in seeds:
        variant = copy.deepcopy(config); variant["replay_seed"] = value; protocol.replay_seed(variant)
        variant["replication_purpose"] = "paired optimization-order confirmation; not independent initialization"
        output.append(variant)
    return output

def matched_initialization(records, context, reference):
    for record in records:
        io.require(record["definition"]["replication_context"] == context, "Candidate receipt belongs to a different matched replicate")
        role = record["summary"]["role"]; initial = record["summary"]["initial_fnv1a64"]
        io.require(role not in reference or reference[role] == initial, "Candidates in a matched replicate started from different actual coefficient banks")
        reference[role] = initial

def task_rows(records, definitions):
    by_scenario = {row["id"]: row for row in definitions}
    grouped = {}
    for receipt in records:
        job = receipt["definition"]["job"]
        for episode in receipt["summary"]["native_suites"]:
            grouped.setdefault((job["role"], episode["scenario"]), []).append((episode, job))
    output = []
    for (role, scenario), episodes in grouped.items():
        definition = by_scenario[scenario]
        measure = definition.get("role_performance", {}).get(str(role), definition["performance"])
        values = []
        for episode, job in episodes:
            if measure["kind"] == "remaining_time_fraction":
                if not episode["passed"]: value = 0.
                else:
                    elapsed = at_path(episode, measure["path"])
                    horizon = next(row["horizon_seconds"] for row in job["cases"] if
                                   (row["scenario"], row["seed"], row["layout"]) == (scenario, episode["seed"], episode["layout"]))
                    io.require(type(elapsed) in (int, float) and 0 <= elapsed <= horizon, "Successful task lacks physical event time")
                    value = (horizon - elapsed) / horizon
            elif measure["kind"] == "metric": value = at_path(episode, measure["path"])
            else: raise ValueError("Unknown pinned task performance rule")
            io.require(type(value) in (int, float) and __import__("math").isfinite(value) and value >= 0, "Unmeasured physical performance")
            values.append(value)
        output.append({"role": role, "case_id": scenario, "qualified": True, "teacher_actions": False, "native_updates": 0,
                       "trials": len(episodes), "successes": sum(episode["passed"] for episode, _ in episodes),
                       "performance": statistics.mean(values), "performance_rule": measure,
                       "performance_direction": measure.get("direction", "maximize")})
    for receipt in records:
        role = receipt["summary"]["role"]
        for suite in receipt["summary"].get("retention") or []:
            key = "retention/" + suite["scenario"]
            if key not in by_scenario: continue
            native = suite["outcome"]; totals = native["totals"]; physical = native["physical_totals"]
            healing = role == 2 and suite["scenario"] == "contacts"
            output.append({"role": role, "case_id": key, "qualified": True, "teacher_actions": False, "native_updates": 0,
                           "trials": totals["rounds"], "successes": totals["rounds_with_heal"] if healing else physical["rounds_with_hostile_applied_damage"],
                           "performance": (totals["effective_healing"] if healing else physical["hostile_applied_damage"]) / totals["rounds"],
                           "input_route": receipt["summary"]["retention_input_route"]})
    return output

def definitions(config, candidate, parents, *, export=False, phase="train", partition="selection", suffix=""):
    output = []
    for role in io.ROLES:
        parent = parents[str(role)]
        job = protocol.build_job(config, candidate, role, parent, phase=phase, partition=partition, export=export, suffix=suffix)
        pins = [config["qualification"], parent["checkpoint"], parent["receipt"]] + list(config["source_pins"])
        pins += io.read(config["qualification"]["path"]).get("evidence", [])
        if phase == "train":
            for item in config["partitions"]["train"]["corpora_by_role"][str(role)]: pins += [item["binary"], item["metadata"]]
            for item in config.get("retention_corpora_by_role", {}).get(str(role), []): pins += [item["binary"], item["metadata"]]
        output.append({"schema": "growth-run-manifest-v1", "job": job, "input_pins": pins,
                       "executable": config["executable"], "candidate_id": candidate["id"],
                       "parent_context": io.object_hash(parents), "replication_context": replication_context(candidate["graph"], parents, config)})
    return output

def original_retention_corpora(qualified_parents):
    """Resolve the four original same-class pools without changing their bytes."""
    output = {}
    for role in io.ROLES:
        source = qualified_parents["classes"][str(role)]["source_manifest"]
        io.verify(source)
        manifest = io.read(source["path"])
        io.require(manifest["role_index"] == role, "Retention source manifest belongs to another class")
        pools = manifest["protocol"]["dataset_identities"]
        io.require(len(pools) == 4, "Expected original four retention pools")
        output[str(role)] = [{"binary": {key: pool[key] for key in ("path", "bytes", "sha256")}, "metadata": pool["metadata"]} for pool in pools]
    return output

def stages(plan):
    """New-layer coarse/local search, then finer joint search on the full graph."""
    rows = []
    for graph, layer in zip(search.GRAPHS, ("D4", "D2", "D3")):
        rows.append({"id": graph + "-transfer-control", "graph": graph, "layers": [layer], "kind": "transfer-control"})
        rows.append({"id": graph + "-coarse", "graph": graph, "layers": [layer], "kind": "coarse",
                     "steps": {}, "budget": plan.get("coarse_budget", 17 if layer == "D4" else 16)})
        for step in search.resolution_steps(search.WIDTHS[layer]):
            rows.append({"id": graph + "-step" + str(step), "graph": graph, "layers": [layer], "kind": "local",
                         "steps": {layer: step}, "budget": plan.get("local_budget", 4)})
        rows.append({"id": graph + "-save-winner", "graph": graph, "kind": "save-winner"})
    joint_layers = plan.get("joint_layers", ["D2", "D3", "D4"])
    io.require(set(joint_layers) <= {"D1", "D2", "D3", "D4"} and joint_layers and
               ("D1" not in joint_layers or plan.get("allow_dense1_joint_treatment", False)), "Dense1 final joint variation needs explicit authorization")
    for all_amounts in ((6, 4, 4, 3), (3, 2, 2, 2), (1, 1, 1, 1)):
        step_map = dict(zip(("D1", "D2", "D3", "D4"), all_amounts))
        amounts = tuple(step_map[name] for name in joint_layers)
        rows.append({"id": "full-joint-" + "-".join(map(str, amounts)), "graph": list(search.GRAPHS)[-1],
                     "layers": joint_layers, "kind": "joint-local",
                     "steps": {name: step_map[name] for name in joint_layers}, "budget": plan.get("joint_budget", 4)})
    rows += [{"id": "final-save-winner", "graph": list(search.GRAPHS)[-1], "kind": "save-winner"},
             {"id": "final-holdout", "graph": list(search.GRAPHS)[-1], "kind": "final-holdout"}]
    return rows

class Controller:
    def __init__(self, plan_path):
        self.plan_path = Path(plan_path).absolute()
        self.plan_pin = io.identity(self.plan_path)
        self.plan = io.read(plan_path)
        io.require(self.plan["schema"] == "activation-growth-controller-plan-v1" and self.plan.get("workers", 3) in (1, 2, 3), "Unsupported growth controller plan")
        self.output = Path(self.plan["output_root"])
        self.lock = threading.RLock()
        self.deadline = dt.datetime.fromisoformat(self.plan["deadline_utc"].replace("Z", "+00:00"))
        self.progress_path = self.output / "growth-progress.json"
        self.state = io.read(self.progress_path) if self.progress_path.exists() else {
            "schema": "growth-controller-progress-v1", "started_utc": io.now(), "stages": [], "selection_records": {},
            "parent_contexts": {}, "stage_best": {}, "winner_checkpoints": {}, "fault_history": []}
        self.state.update(state="preflight", owner_pid=__import__("os").getpid())
        self.state.setdefault("admission_pins", {})
        self.program_pins = self.state.setdefault("program_pins", [io.identity(path) for path in sorted(Path(__file__).parent.glob("*.py"))])
        for pin in self.program_pins: io.verify(pin)
        if self.state.get("error"): self.state["fault_history"].append({"at_utc": io.now(), "error": self.state.pop("error")})

    def stopped(self):
        return dt.datetime.now(dt.timezone.utc) >= self.deadline or any(path.exists() for path in
            (self.output / "STOP_NEW_JOBS", Path(self.plan["control_root"]) / "STOP_NEW_JOBS"))

    def update(self):
        with self.lock:
            remaining = 0
            for requested in stages(self.plan):
                measured = next((row for row in self.state["stages"] if row["id"] == requested["id"]), None)
                if measured and measured["state"] == "complete": continue
                if requested["kind"] == "transfer-control": jobs = 12 if requested["graph"] == "d1-l1-d4" else 6
                elif requested["kind"] in ("save-winner", "final-holdout"): jobs = 6
                else: jobs = 6 * requested["budget"]
                if measured: jobs = max(0, jobs - 6 * measured.get("measured_candidates", 0))
                remaining += jobs
            median = self.state.get("last_native_job_median_seconds")
            eta = remaining * median / self.plan.get("workers", 3) if median is not None else None
            self.state.update(updated_utc=io.now(), deadline_utc=self.plan["deadline_utc"], native_processes=io.native_processes(),
                              available_commit_bytes=io.commit_available(), stopped=self.stopped(),
                              remaining_job_budget=remaining, estimated_remaining_seconds_at_recent_rate=eta,
                              estimate_limit="Approximate recent-rate estimate; deeper graphs and unqualified fixtures may differ; deadline is authoritative",
                              suggested_wake_seconds=900 if self.state.get("state") == "waiting_for_qualification" else 600)
            io.save(self.progress_path, self.state)

    def load_ready(self, graph, partition="selection"):
        runtime_path = self.plan.get("runtime_configs", {}).get(graph) or self.plan["runtime_config"]
        required = (runtime_path, self.plan["corpus_plan"], self.plan["qualification_by_graph"][graph], self.plan["parents_qualified"])
        while not self.stopped():
            if all(Path(path).exists() for path in required):
                runtime, corpus, qualified, parents = [io.read(path) for path in required]
                if qualified.get("passed") and parents.get("passed"):
                    config = {**runtime, **self.plan, **corpus, **self.plan["recipes"][graph],
                              "qualification": io.identity(required[2]), "partitions": corpus["partitions"]}
                    if self.plan.get("retain_original_aim_corpora", False): config["retention_corpora_by_role"] = original_retention_corpora(parents)
                    io.verify(config["executable"])
                    try:
                        for role in io.ROLES:
                            protocol.qualify(qualified, config["executable"]["sha256"], graph, role,
                                             corpus["partitions"][partition]["cases_by_role"][str(role)], partition=partition)
                    except protocol.NotQualified as error:
                        self.state.update(state="waiting_for_qualification", reason=str(error), current_graph=graph); self.update(); time.sleep(10); continue
                    for path in required:
                        key = str(Path(path).absolute())
                        if key in self.state["admission_pins"]: io.verify(self.state["admission_pins"][key])
                        else: self.state["admission_pins"][key] = io.identity(path)
                    return config, parents
            self.state.update(state="waiting_for_qualification", current_graph=graph,
                              reason="Awaiting immutable runtime/corpus/math, oracle and learning-pilot qualification")
            self.update(); time.sleep(10)
        return None, None

    def initial_parents(self, document):
        return {str(role): {"role": role, "checkpoint": document["classes"][str(role)]["checkpoint"],
                           "receipt": io.identity(Path(document["classes"][str(role)]["checkpoint"]["path"]).parent / "results.json")}
                for role in io.ROLES}

    def rank_context(self, graph, parents, config):
        context = replication_context(graph, parents, config)
        candidates = []
        initial_banks = {}
        for entry in self.state["selection_records"].get(context, []):
            records = [runner.load_receipt(reference) for reference in entry["receipts"]]
            matched_initialization(records, context, initial_banks)
            candidates.append({**entry["candidate"], "partition": "selection", "outcomes": task_rows(records, config["case_definitions"])})
        result = scoring.rank(candidates, config["case_definitions"])
        result.update(graph=graph, parent_context=io.object_hash(parents), replication_context=context,
                      replay_seed=protocol.replay_seed(config), independent_initialization_claimed=False,
                      matched_initial_bank_fnv1a64_by_role=initial_banks,
                      replication_limit="Distinct replay orders confirm optimization order only; independent initialization requires independently trained source parents",
                      updated_utc=io.now())
        io.save(self.output / "growth-ranking.json", result)
        return result

    def batch(self, name, config, candidate, parents, **kwargs):
        io.verify(self.plan_pin)
        for pin in self.program_pins: io.verify(pin)
        jobs = definitions(config, candidate, parents, **kwargs)
        engine = runner.Runner(config)
        def observed(progress):
            with self.lock:
                self.state.update(current_batch=name, current_candidate=candidate["id"], batch_completed=progress["completed"],
                    batch_faults=progress["faults"], batch_roles=[{"id": row["id"], "role": row["role"], "state": row["state"],
                    "pid": row.get("pid"), "native_progress": row.get("native_progress")} for row in progress["jobs"]])
                self.update()
        engine.progress_observer = observed
        records = engine.run(name, jobs)
        io.require(len(records) in (0, 6) or self.stopped(), "Incomplete six-class batch; keep partial evidence unranked")
        if len(records) != 6: return None
        durations = [r["summary"]["total_seconds"] for r in records]
        self.state.update(last_native_job_median_seconds=statistics.median(durations),
                          last_batch_cpu_seconds=sum(r.get("actual_process_cpu_seconds", 0) for r in records))
        return records

    def execute(self):
        current_parents = None
        fixed = {"D1": search.DENSE1}
        current_graph = None
        for requested in stages(self.plan):
            if self.stopped(): break
            graph = requested["graph"]
            config, parents_document = self.load_ready(graph, "final-holdout" if requested["kind"] == "final-holdout" else "selection")
            if config is None: break
            if current_parents is None: current_parents = self.initial_parents(parents_document)
            if current_graph != graph:
                current_graph = graph
                self.state["parent_contexts"].setdefault(graph, current_parents)
                current_parents = self.state["parent_contexts"][graph]
            stage = next((s for s in self.state["stages"] if s["id"] == requested["id"]), None)
            if stage and stage["state"] == "complete":
                if stage.get("parents"): current_parents = stage["parents"]
                if stage.get("best_counts"): fixed = stage["best_counts"]
                continue
            if stage is None:
                stage = {**requested, "state": "prepared"}; self.state["stages"].append(stage)
            self.state.update(state="running", current_stage=stage["id"], current_graph=graph)
            joint = requested["kind"] == "joint-local" or requested["id"] in ("final-save-winner", "final-holdout")
            if joint: config.update(self.plan.get("joint_recipe", {}))
            config["activation_treatment_layers"] = self.plan.get("joint_layers", ["D2", "D3", "D4"]) if joint else [{"d1-l1-d4": "D4", "d1-l1-d2-l2-d4": "D2", "d1-l1-d2-l2-d3-l3-d4": "D3"}[graph]]
            config["allow_dense1_activation_treatment"] = joint and self.plan.get("allow_dense1_joint_treatment", False)
            if requested["kind"] == "transfer-control":
                layer = requested["layers"][0]
                control_counts = {**fixed, layer: [0, 0, 0, 0, search.WIDTHS[layer]]}
                control_candidate = {"id": search.candidate_id(graph, control_counts), "graph": graph, "dense_counts": control_counts}
                variants = ["none", "canonical"] if graph == "d1-l1-d4" else ["none"]
                stage.setdefault("controls", {})
                for route in variants:
                    diagnostic = copy.deepcopy(config)
                    diagnostic.setdefault("retention", {}).update(focus_routing=route)
                    io.require("seed" in diagnostic["retention"], "Explicit retention seeds required for raw/canonical diagnostic")
                    records = self.batch(stage["id"] + "-" + route, diagnostic, control_candidate, current_parents,
                                         phase="evaluate", suffix="-control-" + route)
                    if records is None: break
                    stage["controls"][route] = [str(self.output / "receipts" / (r["id"] + ".json")) for r in records]
                if self.stopped(): break
                stage["control_interpretation"] = "Frozen transfer baseline only; raw/canonical input-route differences do not prove a growth defect"
            elif requested["kind"] == "save-winner":
                rank = self.rank_context(graph, current_parents, config)
                io.require(rank["ranking"], "Cannot save an unmeasured winner")
                winner = rank["ranking"][0]
                records = self.batch(stage["id"], config, winner, current_parents, export=True, suffix="-winning-export")
                if records is None: break
                selected = next(row for row in self.state["selection_records"][replication_context(graph, current_parents, config)] if row["candidate"]["id"] == winner["id"])
                originals = {runner.load_receipt(reference)["summary"]["role"]: runner.load_receipt(reference)["summary"] for reference in selected["receipts"]}
                for record in records:
                    original = originals[record["summary"]["role"]]
                    io.require(record["summary"]["final_fnv1a64"] == original["final_fnv1a64"] and
                               record["summary"]["native_suites"] == original["native_suites"], "Winner checkpoint rerun differs from selected policy")
                current_parents = {str(record["summary"]["role"]): {"role": record["summary"]["role"],
                    "checkpoint": record["summary"]["checkpoint_identity"], "receipt": record["summary"]["checkpoint_receipt_identity"]} for record in records}
                fixed = winner["dense_counts"]
                stage.update(parents=current_parents, best_counts=fixed)
                self.state["winner_checkpoints"][graph] = current_parents
            elif requested["kind"] == "final-holdout":
                best = {"graph": graph, "dense_counts": fixed, "id": search.candidate_id(graph, fixed, allow_dense1=config["allow_dense1_activation_treatment"])}
                lock = {"candidate_id": best["id"], "parents": current_parents, "selection_rank": io.identity(self.output / "growth-ranking.json")}
                io.immutable_json(self.output / "final-selection-lock.json", lock)
                config["final_selection_lock"] = lock
                records = self.batch(stage["id"], config, best, current_parents, phase="evaluate", partition="final-holdout")
                if records is None: break
                io.immutable_json(self.output / "final-holdout-results.json", {"selection_lock": lock, "records": records,
                    "used_for_selection": False, "no_player_install": True})
            else:
                context = replication_context(graph, current_parents, config)
                if stage.get("proposal"):
                    proposal = io.read(stage["proposal"]["path"]); io.verify(stage["proposal"])
                else:
                    rank = self.rank_context(graph, current_parents, config)
                    center_cost = 0
                    if requested["kind"] == "joint-local" and not rank["ranking"]:
                        center = {"id": search.candidate_id(graph, fixed, allow_dense1=config["allow_dense1_activation_treatment"]), "graph": graph, "dense_counts": fixed,
                                  "origin": {"kind": "matched-joint-training-center"}}
                        records = self.batch(stage["id"] + "-center", config, center, current_parents)
                        if records is None: break
                        self.state["selection_records"].setdefault(context, []).append({"candidate": center,
                            "receipts": [runner.receipt_reference(r, self.output) for r in records]})
                        rank = self.rank_context(graph, current_parents, config)
                        center_cost = 1
                    prior = [row["candidate"]["dense_counts"] for row in self.state["selection_records"].get(context, [])]
                    anchors = [] if requested["kind"] == "coarse" else rank["ranking"]
                    varying = requested["layers"]
                    proposal = search.propose(graph, fixed, varying, anchors, steps=requested["steps"], budget=max(0, requested["budget"] - center_cost), prior=prior,
                                              allow_dense1=config["allow_dense1_activation_treatment"])
                    proposal["matched_center_cost"] = center_cost
                    path = self.output / "proposals" / (stage["id"] + ".json")
                    io.immutable_json(path, proposal); stage["proposal"] = io.identity(path)
                for candidate in proposal["candidates"]:
                    rows = self.state["selection_records"].setdefault(context, [])
                    if any(row["candidate"]["id"] == candidate["id"] for row in rows): continue
                    records = self.batch(stage["id"] + "-" + candidate["id"], config, candidate, current_parents)
                    if records is None: break
                    rows.append({"candidate": candidate, "receipts": [runner.receipt_reference(r, self.output) for r in records]})
                    stage["measured_candidates"] = stage.get("measured_candidates", 0) + 1
                    self.rank_context(graph, current_parents, config); self.update()
                if self.stopped(): break
                rank = self.rank_context(graph, current_parents, config)
                if rank["ranking"]: fixed = rank["ranking"][0]["dense_counts"]
                stage["best_counts"] = fixed
            stage.update(state="complete", completed_utc=io.now()); self.update()
        self.state.update(state="deadline_or_stop_wrapped" if self.stopped() else "complete_waiting_review",
                          handoff_utc=io.now(), no_general_policy_competence_claim=True)
        self.update()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--execute", action="store_true")
    args = parser.parse_args()
    plan = io.read(args.plan)
    if not args.execute:
        print(json.dumps({"mode": "plan_only", "stages": stages(plan), "native_processes_started": 0}, indent=2)); return
    controller = Controller(args.plan)
    with io.mutex("Local\\AsterhallowGrowthStudyControllerV1", wait_ms=0):
        try: controller.execute()
        except Exception as error:
            controller.state.update(state="fault", error=repr(error), fault_is_policy_score=False)
            io.boundary_stop(controller.output, Path(controller.plan["control_root"]), repr(error))
            try: controller.update()
            except Exception: pass
            raise

if __name__ == "__main__": main()
