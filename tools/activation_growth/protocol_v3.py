"""Growth protocol v3: legacy checks plus motor/objective and v2-parent admission.

Future V8 controllers should call validate_result(..., require_v8_observers=True).
Pre-observer results remain admissible only with legacy/default job options.
This module is a standalone version; it never patches the pinned legacy module.
"""
from pathlib import Path
import hashlib
import math
import struct
try:
    from . import common as io
    from .search import GRAPHS, WIDTHS, DENSE1, checked, candidate_id
except ImportError:
    import common as io
    from search import GRAPHS, WIDTHS, DENSE1, checked, candidate_id

PARTITIONS = {"train": 0, "selection": 1, "final-holdout": 2}
PARAMETERS = {"d1-l1-d4": 25049192, "d1-l1-d2-l2-d4": 28199016, "d1-l1-d2-l2-d3-l3-d4": 31348840}
MATH_CHECKS = ("cpu_gpu_forward", "finite_difference", "freeze_state", "readout_features", "partition_isolation", "transfer_same_class")
LEGACY_REPLAY_PROTOCOL = "opening-and-rare-request-windows-v1; two16-row sequences per accepted update"
SEMANTIC_REPLAY_PROTOCOL = "whole-episode-and-semantic-event-windows-v2; two16-row sequences per accepted update; fresh current-policy prefix memory"
JOB_SCHEMAS = ("typed-growth-job-v1", "typed-growth-job-v2", "typed-growth-job-v3")
CHECKPOINT_SCHEMAS = ("typed-growth-checkpoint-v1", "typed-growth-checkpoint-v2")
CONTROL_CONTRACT_ID = "idle-shifted-radial-tanh-v1"


def fp32_number(value, label):
    io.require(type(value) in (int, float), label + " must be numeric, not bool/string")
    try:
        number = float(value)
        io.require(math.isfinite(number), label + " must be finite")
        result = struct.unpack("<f", struct.pack("<f", number))[0]
    except (OverflowError, struct.error) as error:
        raise ValueError(label + " is outside FP32 range") from error
    io.require(math.isfinite(result), label + " must remain finite in FP32")
    return result


def declared_body_radius(job):
    settings = job.get("typed_controls", {})
    io.require(isinstance(settings, dict) and set(settings) <= {"body_idle_radius"}, "Unknown Typed control option")
    radius = fp32_number(settings.get("body_idle_radius", 0), "Body idle radius")
    io.require(0 <= radius <= 4, "Body idle radius must be within0..4 latent units")
    io.require(radius == 0 or job["schema"] in JOB_SCHEMAS[1:], "Positive motor contract requires job version2 or3")
    return radius


def control_contract(radius):
    return {"id": CONTROL_CONTRACT_ID, "body_idle_radius": radius, "applies_after_sampling": True,
            "stored_corpus_body_labels": "legacy-radial-tanh-v0",
            "training_target_adapter": "legacy-physical-to-declared-inverse-v1"}


def graph_body_radius(graph):
    if "control_contract" not in graph:
        return 0.0
    actual = graph["control_contract"]
    io.require(isinstance(actual, dict) and set(actual) == set(control_contract(1.0)), "Unknown motor contract envelope")
    radius = fp32_number(actual.get("body_idle_radius"), "Recorded body idle radius")
    io.require(0 < radius <= 4 and type(actual["body_idle_radius"]) in (int, float) and
               actual["body_idle_radius"] == radius and actual["applies_after_sampling"] is True and
               actual == control_contract(radius), "Unknown motor contract or non-exact FP32 radius")
    return radius


def committed_parent(job, report):
    """Validate committed growth parents; older direct-export receipts stay legacy."""
    if not job.get("parent_receipt"):
        return None
    parent = io.read(job["parent_receipt"])
    schema = parent.get("schema", "")
    if schema not in CHECKPOINT_SCHEMAS:
        io.require(not str(schema).startswith("typed-growth-checkpoint-"), "Unknown growth checkpoint envelope")
        return None
    io.require(parent.get("completed") is True and type(parent.get("role")) is int and
               parent["role"] == job["role"], "Uncommitted or cross-role growth parent")
    graph = parent["graph"]
    graph_id = graph.get("id")
    io.require(graph_id in GRAPHS and type(graph.get("recurrent_stages")) is int and
               graph["recurrent_stages"] == len(GRAPHS[graph_id]) - 1 and
               graph.get("input_complex_columns") == 13590 and graph.get("lstm_width") == 384 and
               graph.get("clock_parameters") == 0 and graph.get("real_parameters") == PARAMETERS[graph_id],
               "Committed parent graph geometry differs")
    io.require(set(graph["dense_counts"]) == set(GRAPHS[graph_id]), "Committed parent Dense layers differ")
    for name, counts in graph["dense_counts"].items():
        checked(counts, WIDTHS[name])
    validate_graph_descriptor(graph, {"graph": graph_id})
    radius = graph_body_radius(graph)
    io.require((radius > 0) == (schema == "typed-growth-checkpoint-v2"), "Checkpoint version and motor envelope disagree")
    io.require(type(parent.get("bytes")) is int and parent["bytes"] == 4 * graph["real_parameters"], "Committed parent bank byte count differs")
    digest = parent.get("weights_fnv1a64")
    io.require(isinstance(digest, str) and len(digest) == 16 and all(c in "0123456789abcdef" for c in digest) and
               report["transfer"].get("parent_fnv1a64") == digest, "Committed parent transfer digest differs")
    if job.get("parent_checkpoint"):
        io.require(Path(parent["weights_path"]).resolve() == Path(job["parent_checkpoint"]).resolve(), "Committed parent bank path differs")
    return parent


def validate_motor_contract(report, job):
    io.require(job.get("schema") in JOB_SCHEMAS, "Unsupported growth job schema")
    radius = declared_body_radius(job)
    io.require(graph_body_radius(report["graph"]) == radius, "Reported graph motor contract differs from declared FP32 radius")
    parent = committed_parent(job, report)
    parent_radius = graph_body_radius(parent["graph"]) if parent is not None else 0.0
    if job.get("parent_receipt") and parent_radius != radius:
        io.require(job.get("allow_control_contract_treatment") is True, "Parent motor contract differs without explicit intervention permission")
        actual = report.get("control_contract_intervention")
        expected = {"from_body_idle_radius": parent_radius, "to_body_idle_radius": radius,
                    "changes_policy_with_identical_weights": True, "compatibility_claim": False}
        io.require(isinstance(actual, dict) and actual == expected and
                   actual.get("changes_policy_with_identical_weights") is True and actual.get("compatibility_claim") is False and
                   type(actual.get("from_body_idle_radius")) in (int, float) and type(actual.get("to_body_idle_radius")) in (int, float),
                   "Native motor intervention envelope differs")
    else:
        io.require("control_contract_intervention" not in report, "Unexpected motor intervention claim")
    transform = report.get("supervised_body_label_transform")
    if job["mode"] == "train" and radius > 0:
        io.require(isinstance(transform, dict) and transform.get("source") == "immutable corpus legacy-radial-tanh-v0" and
                   transform.get("destination") == control_contract(radius) and
                   graph_body_radius({"control_contract": transform.get("destination")}) == radius and
                   transform.get("applied_only_to_copied_supervised_labels") is True and
                   transform.get("actor_critic_behavior_retargeted") is False and transform.get("original_corpus_bytes_changed") is False,
                   "Body label conversion is not immutable-source/copied-supervision only")
        available = report["label_coverage"]["rows"]
        io.require(type(available) is int and available > 0 and type(transform.get("rows")) is int and transform["rows"] == available and
                   type(transform.get("nonzero_physical_rows")) is int and 0 <= transform["nonzero_physical_rows"] <= available,
                   "Body label conversion rows differ from all available training rows")
        error = transform.get("maximum_physical_roundtrip_error")
        io.require(type(error) in (int, float) and math.isfinite(error) and error >= 0, "Body label conversion roundtrip error is not finite/nonnegative")
    else:
        io.require(transform is None, "Unexpected supervised body conversion outside positive-radius training")
    return radius


def validate_training_objective(report, job, *, require_v8_observers=False):
    explicit = "training_options" in job
    expected_weight = 1.0
    if explicit:
        settings = job["training_options"]
        io.require(job["schema"] == "typed-growth-job-v3" and job["mode"] == "train" and
                   isinstance(settings, dict) and set(settings) == {"look_loss_weight"}, "Unknown or non-version3 training objective")
        expected_weight = fp32_number(settings["look_loss_weight"], "Look loss weight")
        io.require(0 < expected_weight <= 128, "Look loss weight must be within0..128, excluding0")
    actual = report.get("training_objective")
    if job["mode"] != "train":
        io.require(actual is None, "Evaluation unexpectedly reports a training objective")
        return expected_weight
    new_options = job["schema"] != JOB_SCHEMAS[0] or any(key in job for key in
                    ("typed_controls", "training_options", "allow_control_contract_treatment"))
    io.require(actual is not None or not (require_v8_observers or new_options), "New/V8 training requires actual objective observer")
    if actual is not None:
        source = "explicit version3 job" if explicit else "legacy growth default"
        io.require(isinstance(actual, dict) and set(actual) == {"look_loss_weight", "source", "aim_only", "bow_only"} and
                   type(actual.get("look_loss_weight")) in (int, float) and math.isfinite(actual["look_loss_weight"]) and
                   actual["look_loss_weight"] == expected_weight and actual.get("source") == source and
                   actual.get("aim_only") is False and actual.get("bow_only") is False,
                   "Actual native loss objective/look weight or aim/bow-only scope differs")
    return expected_weight

class NotQualified(ValueError): pass

def replay_seed(config):
    value = config.get("replay_seed", 0)
    io.require(type(value) is int and 0 <= value < 2**32, "Replay-order seed must be an unsigned32-bit integer")
    return value

def validate_replication_semantics(report, job):
    actual = report.get("replication_semantics")
    if actual is None:
        io.require(replay_seed(job) == 0, "Frozen pre-replay runtime cannot confirm a nonzero replay ordering")
        return None
    stages = list(GRAPHS).index(job["graph"]) + 1
    if job.get("parent_receipt"):
        parent = io.read(job["parent_receipt"])
        parent_stages = parent["graph"]["recurrent_stages"] if parent.get("schema") in CHECKPOINT_SCHEMAS else 0
        io.require(report["transfer"]["parent_stages"] == parent_stages, "Reported replication parent graph differs from pinned receipt")
        controls_new = parent_stages > 0 and parent_stages < stages
    elif job.get("allow_fresh_diagnostic", False): controls_new = True
    else:
        parent_stages = report["transfer"].get("parent_stages", 0)
        controls_new = parent_stages > 0 and parent_stages < stages
    io.require(type(actual.get("initialization_seed")) is int and actual["initialization_seed"] == job.get("seed", 836031) and
               actual.get("initialization_seed_changes_retained_or_identity_coefficients") is False and
               actual.get("initialization_seed_controls_new_coefficients") is controls_new and
               type(actual.get("replay_seed")) is int and actual["replay_seed"] == replay_seed(job) and
               isinstance(actual.get("scope"), str) and actual["scope"], "Native replication semantics differ from parent/new-coefficient/replay treatment")
    return actual

def checkpoint_location(state_root, job_id, maximum_characters=240):
    """Bound normal Win32 paths before a native export can create any files."""
    io.require(isinstance(job_id, str) and job_id, "Checkpoint leaf requires an immutable full job ID")
    io.require(type(maximum_characters) is int and 128 <= maximum_characters <= 240, "Checkpoint path ceiling must be conservative Win32 length")
    root = Path(state_root).resolve()
    io.require(root.drive.lower() == "c:", "Checkpoint root must remain on ordinary C state")
    leaf = "g-" + hashlib.sha256(job_id.encode("utf-8")).hexdigest()[:20]
    directory = root / leaf
    lengths = {}
    for name in ("weights.f32", "weights.f32.pending", "checkpoint.json", "checkpoint.json.tmp"):
        path = directory / name
        length = len(str(path).encode("utf-16-le")) // 2
        io.require(length <= maximum_characters and all(len(p.encode("utf-16-le")) // 2 <= 255 for p in path.parts[1:]),
                   "Checkpoint export path exceeds declared Win32 length ceiling; use a shorter registered C root")
        lengths[name] = length
    return directory, {"protocol": "sha256-job-id-first20-v1", "leaf": leaf, "full_job_id": job_id,
                       "maximum_characters": maximum_characters, "path_lengths_utf16": lengths}

def partition_cases(cases, partition):
    io.require(partition in PARTITIONS, "Unknown train/selection/final partition")
    namespace = PARTITIONS[partition]
    identities = set()
    for case in cases:
        seed, layout = case["seed"], case["layout"]
        io.require(type(seed) is int and 0 <= seed < 2 ** 32 and seed >> 30 == namespace, "Seed namespace crosses partition")
        io.require(type(layout) is int and 0 <= layout < 12 and layout // 4 == namespace, "Layout family crosses partition")
        io.require(type(case["horizon_seconds"]) is int and 8 <= case["horizon_seconds"] <= 60, "Unbounded native horizon")
        key = (case["scenario"], seed, layout)
        io.require(key not in identities, "Duplicate episode identity")
        identities.add(key)

def training_corpora(pins, role):
    io.require(pins, "Explicit nonempty training corpus required")
    paths, seeds = [], set()
    for item in pins:
        io.verify(item["binary"]); io.verify(item["metadata"])
        metadata = io.read(item["metadata"]["path"])
        io.require(metadata["schema"] == "typed-microarena-corpus-v1" and metadata["version"] == 1 and
                   metadata["no_model_memory_labels"] is True, "Unsupported corpus ABI or memory-label leakage")
        for episode in metadata["episodes"]:
            metrics = episode["metrics"]
            io.require(metrics["role_index"] == role and metrics["split"] == "train" and
                       metrics["seed"] >> 30 == 0 and metrics["layout"] // 4 == 0, "Training corpus contains other class/selection/final rows")
            io.require(metrics["teacher_actions_executed"] and metrics["accepted_training_updates"] == 0 and metrics["passed"],
                       "Unsolved fixture or non-teacher corpus is not training evidence")
            io.require(episode["count"] >= 32, "Corpus episode shorter than supervised window")
            io.require(metrics["scenario"] != "navigation-raw", "Raw navigation is a separate assistance diagnostic, not joint strategic training")
            key = (metrics["scenario"], metrics["seed"], metrics["layout"])
            io.require(key not in seeds, "Duplicate training episode across corpora")
            seeds.add(key)
        paths.append(item["binary"]["path"])
    return paths

def qualify(document, executable_sha, graph, role, cases, *, partition="selection", require_pilot=True):
    if not document.get("passed"):
        raise NotQualified("Native numerical/fixture qualification is pending")
    io.require(document.get("schema") == "typed-growth-qualification-v1" and
               document.get("executable_sha256") == executable_sha, "Qualification belongs to another schema/executable")
    if graph not in document.get("supported_graphs", []): raise NotQualified("Graph is not numerically qualified")
    if not all(document.get("checks", {}).get(name) is True for name in MATH_CHECKS):
        raise NotQualified("Forward/gradient/freeze/readout/partition/transfer qualification incomplete")
    if require_pilot and not document.get("learning_pilot", {}).get("passed"):
        raise NotQualified("Positive-learning pilot has not qualified the composition sweep")
    available = document.get("case_qualifications", document.get("qualified_cases", []))
    for case in cases:
        # Full episode identities are required in production calls. Scenario
        # strings are retained only for lightweight schema/capability probes.
        matches = [row for row in available if row.get("role", row.get("role_index")) == role and
                   row["scenario"] == (case["scenario"] if isinstance(case, dict) else case) and
                   row.get("passed", row.get("oracle_passed", False))]
        if isinstance(case, dict):
            matches = [row for row in matches if row.get("split") == partition and row.get("layout") == case["layout"] and row.get("seed") == case["seed"]]
        if not matches: raise NotQualified("Case/class/seed/layout/partition oracle qualification is missing")
    for pin in document.get("evidence", []): io.verify(pin)

def build_job(config, candidate, role, parent, *, phase="train", partition="selection", export=False, suffix=""):
    io.require(not any(key in config for key in ("typed_controls", "training_options", "allow_control_contract_treatment")),
               "Legacy builder cannot silently drop new options; construct an explicit versioned motor/objective job")
    graph = candidate["graph"]
    io.require(role in io.ROLES and graph in GRAPHS, "Graph/class outside growth study")
    io.require(set(candidate["dense_counts"]) == set(GRAPHS[graph]), "Dense layer names differ from graph")
    for name, counts in candidate["dense_counts"].items(): checked(counts, WIDTHS[name])
    layers = config["activation_treatment_layers"]
    io.require(isinstance(layers, list) and len(set(layers)) == len(layers) and all(name in GRAPHS[graph] for name in layers),
               "Activation treatment names an absent or duplicate Dense layer")
    allow_dense1 = config.get("allow_dense1_activation_treatment", False) and "D1" in config["activation_treatment_layers"]
    io.require(allow_dense1 or candidate["dense_counts"]["D1"] == DENSE1, "Dense1 distribution must remain fixed outside explicit final joint treatment")
    io.require(partition in ("selection", "final-holdout"), "Autonomous evaluation cannot rank training episodes")
    if partition == "final-holdout":
        io.require(config.get("final_selection_lock"), "Final holdout requires an immutable selected-candidate lock")
        io.require(config["final_selection_lock"]["candidate_id"] == candidate["id"], "Holdout candidate differs from frozen selection")
    cases = config["partitions"][partition]["cases_by_role"][str(role)]
    io.require(config.get("diagnostic_only", False) or all(case["scenario"] != "navigation-raw" for case in cases),
               "Unobservable raw/route assistance intervention cannot enter strategic selection")
    partition_cases(cases, partition)
    qualify(io.read(config["qualification"]["path"]), config["executable"]["sha256"], graph, role,
            cases, partition=partition, require_pilot=phase == "train" and not config.get("pilot_job", False))
    io.verify(parent["checkpoint"]); io.verify(parent["receipt"])
    parent_document = io.read(parent["receipt"]["path"])
    native_parent_role = parent_document.get("role") if parent_document.get("schema") == "typed-growth-checkpoint-v1" else parent_document["results"][0]["class"]
    io.require(parent["role"] == role and Path(parent["checkpoint"]["path"]).resolve().drive.lower() == "c:",
               "Same-class ordinary-C parent checkpoint required")
    io.require(native_parent_role == role, "Parent receipt belongs to a different class")
    parent_counts = parent_document["graph"]["dense_counts"] if parent_document.get("schema") == "typed-growth-checkpoint-v1" else {"D1": parent_document["results"][0]["configuration"]["dense_neuron_counts"][0]}
    for name in set(parent_counts) & set(candidate["dense_counts"]):
        io.require(parent_counts[name] == candidate["dense_counts"][name] or name in config["activation_treatment_layers"],
                   "A retained activation profile changed outside the declared treatment")
    treatment = {"candidate": candidate_id(graph, candidate["dense_counts"], allow_dense1=allow_dense1), "role": role, "mode": phase,
                 "partition": partition, "parent": parent, "seed": config["seed"], "replay_seed": replay_seed(config), "executable": config["executable"],
                 "schedule": config.get("schedule", []) if phase == "train" else [], "cases": cases,
                 "corpora": config["partitions"]["train"].get("corpora_by_role", {}).get(str(role), []) if phase == "train" else [],
                 "fit_readouts": config.get("fit_readouts", True), "readout_max_rows": config.get("readout_max_rows", 640),
                 "retention": config.get("retention"), "retention_corpora": config.get("retention_corpora_by_role", {}).get(str(role), []) if phase == "train" else [],
                 "activation_treatment_layers": layers, "export": export}
    if "expected_replay_protocol" in config:
        io.require(config["expected_replay_protocol"] in (LEGACY_REPLAY_PROTOCOL,SEMANTIC_REPLAY_PROTOCOL),"Unrecognized replay treatment requires a protocol revision")
        treatment["expected_replay_protocol"] = config["expected_replay_protocol"]
    name = f"{candidate_id(graph,candidate['dense_counts'],allow_dense1=allow_dense1)}-r{role}-{phase}-{partition}-{io.object_hash(treatment)[:12]}{suffix}"
    output = Path(config["output_root"]) / "jobs" / name
    state, state_preflight = checkpoint_location(config["state_root"], name, config.get("maximum_checkpoint_path_characters", 240))
    io.require(state.resolve().drive.lower() == "c:" and state.resolve().is_relative_to(Path(config["runtime_root"]).resolve()),
               "Checkpoint root must be returned registered C state inside runtime")
    job = {"schema": "typed-growth-job-v1", "id": name, "mode": phase, "assets": config["assets"], "role": role,
           "graph": graph, "dense_counts": candidate["dense_counts"], "seed": config["seed"], "replay_seed": replay_seed(config),
           "parent_checkpoint": parent["checkpoint"]["path"], "parent_receipt": parent["receipt"]["path"],
           "allow_fresh_diagnostic": False, "output_directory": str(output), "partition": partition, "cases": cases,
           "qualification": config["qualification"]["path"], "export_checkpoint": export,
           "activation_treatment_layers": config["activation_treatment_layers"],
           "runtime_root": config["runtime_root"], "state_directory": str(state), "checkpoint_path_preflight": state_preflight}
    if "expected_replay_protocol" in config: job["expected_replay_protocol"] = config["expected_replay_protocol"]
    if phase == "train":
        job["corpora"] = training_corpora(config["partitions"]["train"]["corpora_by_role"][str(role)], role)
        job["schedule"] = config["schedule"]
        io.require(job["schedule"] and sum(row["updates"] for row in job["schedule"]) <= config.get("maximum_updates_per_job", 256),
                   "Explicit bounded phase recipe required")
        for row in job["schedule"]:
            io.require(row["name"] in ("adapt-heads", "adapt-new", "joint") and type(row["updates"]) is int and row["updates"] >= 0,
                       "Invalid phase schedule")
        job.update(fit_readouts=config.get("fit_readouts", True), readout_max_rows=config.get("readout_max_rows", 640))
        if config.get("retention_corpora_by_role"):
            legacy = config["retention_corpora_by_role"][str(role)]
            for pool in legacy: io.verify(pool["binary"]); io.verify(pool["metadata"])
            job["retention_corpora"] = [{"path": pool["binary"]["path"], "metadata": pool["metadata"]["path"]} for pool in legacy]
    if config.get("retention"): job["retention"] = config["retention"]
    return job

def expected_trainable_mask(graph, phase):
    matrices = graph["matrices"]
    io.require([row["matrix"] for row in matrices] == list(range(len(matrices))), "Matrix descriptor indices are inconsistent")
    dense = [row["matrix"] for row in matrices if row["kind"] == 0]
    recurrent = [row["matrix"] for row in matrices if row["kind"] == 1]
    heads = [row["matrix"] for row in matrices if row["kind"] in (2, 3)]
    io.require(len(dense) == graph["recurrent_stages"] + 1 and len(recurrent) == graph["recurrent_stages"] and len(heads) == 2,
               "Unknown matrix kind/graph contract")
    name = phase["name"]
    if name == "adapt-heads": selected = [dense[-1], *heads]
    elif name == "adapt-new": selected = [dense[-2], recurrent[-1], dense[-1], *heads]
    elif name == "joint": selected = list(range(len(matrices)))
    else: raise ValueError("Unknown training phase")
    mask = phase.get("trainable_matrix_mask", sum(1 << index for index in selected))
    io.require(type(mask) is int and mask >= 0 and mask >> len(matrices) == 0, "Custom trainability mask is outside graph")
    if phase.get("freeze_dense1", False): mask &= ~(1 << dense[0])
    return mask

def validate_graph_descriptor(graph, job):
    layers = GRAPHS[job["graph"]]
    recurrent_dense = [name for name in layers if name != "D4"]
    shapes = []
    for index, name in enumerate(recurrent_dense):
        width = WIDTHS[name]
        shapes += [(0, width, 13590 if index == 0 else 384), (1, 4 * 384, width + 384)]
    shapes += [(0, 384, 384), (2, 26, 384), (3, 410, 384)]
    actual = graph["matrices"]
    io.require(len(actual) == len(shapes) and graph["recurrent_stages"] == len(recurrent_dense), "Wrong matrix/recurrent stage count")
    offset = 0
    for index, (matrix, shape) in enumerate(zip(actual, shapes)):
        io.require((matrix["kind"], matrix["rows"], matrix["columns"]) == shape and matrix["matrix"] == index,
                   "Actual matrix shape differs from the progressive graph")
        words = 2 * shape[1] * (shape[2] + 1)
        io.require(matrix["real_word_offset"] == offset and matrix["real_words"] == words, "Matrix coefficient span differs")
        offset += words
    io.require(offset == graph["real_parameters"], "Coefficient spans do not cover the model")

def validate_result(report, job, *, require_v8_observers=False):
    io.require(report.get("schema") == "typed-growth-result-v1" and report.get("completed") is True and report["job"] == job,
               "Native result is incomplete or does not echo the exact pinned job")
    io.require(report["role"] == job["role"] and report["actual_battleground_loads"] == 0, "Cross-class or full-battleground evaluation")
    io.require(isinstance(report["device"], str) and report["device"].startswith("DirectCompute"), "Unqualified CPU/backend fallback")
    for key in ("initial_fnv1a64", "final_fnv1a64"):
        value = report[key]
        io.require(isinstance(value, str) and len(value) == 16 and all(c in "0123456789abcdef" for c in value), "Invalid native coefficient digest")
    graph = report["graph"]
    body_idle_radius = validate_motor_contract(report, job)
    look_loss_weight = validate_training_objective(report, job, require_v8_observers=require_v8_observers)
    io.require(graph["id"] == job["graph"] and graph["dense_counts"] == job["dense_counts"] and graph["clock_parameters"] == 0 and
               graph["input_complex_columns"] == 13590 and graph["lstm_width"] == 384 and
               graph["real_parameters"] == PARAMETERS[job["graph"]], "Reported architecture/count layout differs")
    validate_graph_descriptor(graph, job)
    expected_updates = sum(row["updates"] for row in job.get("schedule", []))
    io.require(type(report["accepted_updates"]) is int and report["accepted_updates"] == expected_updates and
               type(report["rejected_updates"]) is int and report["rejected_updates"] == 0 and report["critic_unchanged"], "Actual GPU update count/critic integrity differs")
    io.require(report["transfer"]["same_class"] and not report["transfer"]["optimizer_continuation"], "Invalid same-class weight-only transfer provenance")
    replication = validate_replication_semantics(report, job)
    phases = report.get("phases", [])
    io.require(len(phases) == len(job.get("schedule", [])), "Phase schedule incomplete")
    gpu_seconds = 0
    previous_state = None
    for actual, requested in zip(phases, job.get("schedule", [])):
        io.require(actual["trainable_matrix_mask"] == expected_trainable_mask(graph, requested), "Native trainability mask differs from requested semantic phase")
        io.require(actual["name"] == requested["name"] and actual["accepted_updates"] == requested["updates"] and
                   actual["frozen_state_unchanged"] is True and len(actual["loss_by_update"]) == requested["updates"], "Training phase counters/freeze proof differ")
        io.require(actual["delivered_label_coverage"]["rows"] == 32 * requested["updates"], "Actual delivered labels differ from accepted GPU batches")
        io.require(all(math.isfinite(value) for value in actual["loss_by_update"]), "Nonfinite actual training loss")
        io.require(math.isfinite(actual["seconds"]) and actual["seconds"] >= 0, "Invalid measured GPU phase time")
        gpu_seconds += actual["seconds"]
        io.require(len(actual["before_state"]) == len(actual["after_state"]) == len(graph["matrices"]), "Missing matrix optimizer/freeze snapshots")
        io.require([row["matrix"] for row in actual["before_state"]] == [row["matrix"] for row in graph["matrices"]] ==
                   [row["matrix"] for row in actual["after_state"]], "Matrix optimizer snapshot identity differs")
        if previous_state is not None: io.require(actual["before_state"] == previous_state, "Optimizer state/counters were reset between in-process phases")
        for before, after in zip(actual["before_state"], actual["after_state"]):
            if not actual["trainable_matrix_mask"] & (1 << before["matrix"]): io.require(before == after, "Frozen matrix/moment/counter changed")
            else: io.require(after["steps"] == before["steps"] + requested["updates"], "Trainable matrix actual step counter did not advance as requested")
        previous_state = actual["after_state"]
    io.require(bool(report.get("readout_fit")) == bool(job.get("fit_readouts", False)), "CPU readout fit differs from requested treatment")
    if job["mode"] == "train":
        io.require(report["replay_protocol"] == job.get("expected_replay_protocol",LEGACY_REPLAY_PROTOCOL) and
                   report["delivered_training_label_coverage"]["rows"] == 32 * expected_updates,
                   "Replay schedule or actual delivered GPU training rows differs")
        io.require(0 <= report["distinct_training_rows_exposed"] <= report["delivered_training_label_coverage"]["rows"], "Invalid distinct exposed training count")
        retained = report.get("retention_training_data", [])
        io.require(len(retained) == len(job.get("retention_corpora", [])), "Retention training corpus provenance differs")
        for actual, requested in zip(retained, job.get("retention_corpora", [])):
            io.require(Path(actual["path"]).resolve() == Path(requested["path"]).resolve() and
                       Path(actual["metadata"]).resolve() == Path(requested["metadata"]).resolve() and
                       actual["training_episodes_used"] == 4 and actual["held_out_rows_used"] == 0 and
                       actual["input_route"] == "original complete observed packets", "Legacy held-out rows or another input route entered retention training")
    if report.get("readout_fit"):
        fit = report["readout_fit"]
        io.require(not fit["held_out_labels_used"] and not fit["critic_trained"] and fit["rows"] > 0, "CPU fit provenance/rows/critic violation")
        for head in fit["heads"]:
            if head.get("unchanged"): io.require(head["eligible_rows"] == 0 or head.get("skipped_due_to_missing_cached_label"), "Unexplained unfitted offered head")
            else: io.require(math.isfinite(head["gradient_max"]) and head["gradient_max"] < 1e-7, "CPU output fit did not converge")
    native = report["native_suites"]
    io.require(len(native) == len(job["cases"]), "Missing native task episodes")
    for actual, requested in zip(native, job["cases"]):
        io.require(actual["role_index"] == job["role"] and actual["scenario"] == requested["scenario"] and
                   actual["seed"] == requested["seed"] and actual["layout"] == requested["layout"] and actual["split"] == job["partition"],
                   "Native task identity/partition differs")
        io.require(not actual["teacher_actions_executed"] and actual["competency_qualification"] and actual["accepted_training_updates"] == 0 and
                   actual["recurrent_continuity_max_error"] == 0, "Native evaluation is assisted, trained or recurrently discontinuous")
    for suite in report.get("retention", []):
        outcome = suite["outcome"]
        io.require(not outcome["teacher_enabled"] and outcome["updates"] == 0 and outcome["competency_qualification"], "Retention was assisted or trained")
        io.require(all(row["recurrent_continuity"]["max_absolute_error"] == 0 for row in outcome["episodes"]), "Retention recurrent state discontinuity")
    if job.get("retention"):
        requested_retention = job["retention"]
        io.require(report["retention_input_route"] == requested_retention.get("focus_routing", "none"), "Retention input-route diagnostic differs")
        io.require([suite["scenario"] for suite in report["retention"]] == requested_retention.get("scenarios", ["foundation", "contacts"]), "Retention case list differs")
    io.require(bool(report.get("checkpoint")) == job["export_checkpoint"], "Checkpoint export differs from request")
    return {"role": job["role"], "graph": job["graph"], "dense_counts": job["dense_counts"],
            "accepted_gpu_updates": report["accepted_updates"], "gpu_training_elapsed_seconds": gpu_seconds,
            "delivered_training_label_coverage": report.get("delivered_training_label_coverage"),
            "available_training_label_coverage": report.get("label_coverage"),
            "retention_training_data": report.get("retention_training_data"),
            "distinct_training_rows_exposed": report.get("distinct_training_rows_exposed"),
            "rejected_gpu_updates": report["rejected_updates"],
            "readout_feature_collection_seconds": report.get("readout_feature_collection_seconds"),
            "cpu_readout_fit_seconds": report.get("cpu_readout_fit_seconds"),
            "cpu_fit": report.get("readout_fit"), "native_suites": native, "retention": report.get("retention"),
            "retention_input_route": report.get("retention_input_route"),
            "initial_fnv1a64": report["initial_fnv1a64"], "final_fnv1a64": report["final_fnv1a64"],
            "gpu_buffer_bytes": report["gpu_buffer_bytes"], "total_seconds": report["total_seconds"],
            "replication_semantics": replication, "replay_seed": job.get("replay_seed", 0),
            "independent_initialization_claimed": False, "checkpoint": report.get("checkpoint"),
            "body_idle_radius": body_idle_radius, "look_loss_weight": look_loss_weight,
            "training_objective_observer_present": report.get("training_objective") is not None,
            "require_v8_observers": require_v8_observers,
            "supervised_body_label_transform": report.get("supervised_body_label_transform")}
