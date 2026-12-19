"""CPU-only source contracts. Set GROWTH_TEST_ROOT to managed disposable fixtures."""
import copy
import json
import os
from pathlib import Path
import threading
import time
import unittest
import uuid
from unittest import mock
import contextlib
try:
    from . import common as io, controller, protocol, runner, scoring, search, prepare_plans
except ImportError:
    import common as io
    import controller, protocol, runner, scoring, search, prepare_plans

class PlanTests(unittest.TestCase):
    def test_four_yaw_families_and_disjoint_partition_confirmation_seeds(self):
        seen = set()
        for partition,namespace in protocol.PARTITIONS.items():
            for confirmation in (False,True):
                cases = prepare_plans.case_bank(partition,confirmation)
                self.assertEqual(len(cases),36)
                self.assertNotIn("navigation-raw",{c["scenario"] for c in cases})
                for _,scenario in prepare_plans.SCENARIOS:
                    rows=[c for c in cases if c["scenario"]==scenario]
                    self.assertEqual({c["layout"] for c in rows},set(range(4*namespace,4*namespace+4)))
                    self.assertEqual({c["seed"]>>30 for c in rows},{namespace})
                seeds={c["seed"] for c in cases}
                self.assertEqual(len(seeds),36)
                self.assertFalse(seen & seeds); seen.update(seeds)
                self.assertEqual(cases,prepare_plans.case_bank(partition,confirmation))

    def test_case_scoring_keeps_healing_and_committed_event_latency(self):
        definitions={row["id"]:row for row in prepare_plans.case_definitions()}
        self.assertEqual(len(definitions),11)
        self.assertEqual(definitions["focus-support"]["role_performance"]["2"]["path"],"physical.effective_healing")
        self.assertEqual(definitions["capture"]["performance"]["path"],"physical.capture_seconds")
        self.assertEqual(definitions["defend-post"]["performance"]["path"],"physical.defense_seconds")
        self.assertTrue(all(row["roles"]==list(io.ROLES) for row in definitions.values()))

class SearchTests(unittest.TestCase):
    def test_coarse_covers_pure_and_pairs(self):
        for width in (384, 512):
            values = search.coarse(width)
            self.assertEqual(len(values), 16)
            self.assertEqual(len(set(values)), 16)
            for index in range(5): self.assertIn(tuple(width if i == index else 0 for i in range(5)), values)
            self.assertTrue(all(sum(row) == width for row in values))
        self.assertIn((24, 296, 0, 64, 0), search.coarse(384, include_scaled_prior=True))
        self.assertEqual(len(search.coarse(384, include_scaled_prior=True)), 17)
        fixed = {"D1": search.DENSE1, "D4": [0, 0, 0, 0, 384]}
        hypothesis = search.propose("d1-l1-d4", fixed, ["D4"], [], steps={}, budget=17)["candidates"]
        self.assertEqual(hypothesis[-1]["dense_counts"]["D4"], [24, 296, 0, 64, 0])
        self.assertEqual(hypothesis[-1]["origin"]["kind"], "scaled-dense1-mix-hypothesis")

    def test_exact_blend_and_neighbors(self):
        self.assertEqual(search.blend([384, 0, 0, 0, 0], [0, 384, 0, 0, 0], "1/3", 384), (256, 128, 0, 0, 0))
        fixed = {"D1": search.DENSE1, "D4": [0, 384, 0, 0, 0]}
        anchor = {"id": "center", "dense_counts": fixed}
        result = search.propose("d1-l1-d4", fixed, ["D4"], [anchor], steps={"D4": 6}, budget=4, prior=[fixed])
        self.assertEqual(result["candidate_count"], 4)
        self.assertTrue(all(sum(row["dense_counts"]["D4"]) == 384 for row in result["candidates"]))
        self.assertTrue(all(row["dense_counts"]["D1"] == search.DENSE1 for row in result["candidates"]))
        self.assertEqual(search.resolution_steps(384)[-1], 6)
        self.assertEqual(search.resolution_steps(512)[-1], 8)
        exhausted = search.propose("d1-l1-d4", fixed, ["D4"], [anchor], steps={"D4": 6}, budget=0, prior=[fixed])
        self.assertEqual(exhausted["candidate_count"], 0)

    def test_growth_stage_order(self):
        rows = controller.stages({})
        self.assertEqual(rows[0]["kind"], "transfer-control")
        self.assertEqual(rows[1]["kind"], "coarse")
        self.assertEqual(rows[-1]["kind"], "final-holdout")
        self.assertEqual(sum(row["kind"] == "save-winner" for row in rows), 4)
        self.assertEqual([row["budget"] for row in rows if row["kind"] == "coarse"], [17, 16, 16])

    def test_replay_replicates_keep_parent_data_and_order_matched(self):
        config = {"seed": 836031, "executable": {"sha256": "exe"}, "partitions": {
            "train": {"corpora_by_role": {"0": ["train-pin"]}}, "selection": {"cases_by_role": {"0": ["case-pin"]}}}}
        parents = {"0": {"checkpoint": {"sha256": "parent"}}}
        pair = controller.optimization_order_pair(config, [37, 79])
        self.assertNotIn("replay_seed", config)
        self.assertEqual(pair[0]["seed"], pair[1]["seed"])
        self.assertEqual(pair[0]["partitions"], pair[1]["partitions"])
        contexts = [controller.replication_context("d1-l1-d4", parents, item) for item in pair]
        self.assertNotEqual(contexts[0], contexts[1])
        self.assertEqual(contexts[0], controller.replication_context("d1-l1-d4", parents, copy.deepcopy(pair[0])))
        changed = copy.deepcopy(parents); changed["0"]["checkpoint"]["sha256"] = "another-parent"
        self.assertNotEqual(contexts[0], controller.replication_context("d1-l1-d4", changed, pair[0]))
        changed = copy.deepcopy(pair[0]); changed["partitions"]["train"]["corpora_by_role"]["0"] = ["other-data"]
        self.assertNotEqual(contexts[0], controller.replication_context("d1-l1-d4", parents, changed))
        with self.assertRaises(ValueError): controller.optimization_order_pair(config, [37, 37])
        with self.assertRaises(ValueError): controller.optimization_order_pair(config, [37, -1])

    def test_matched_replicate_checks_actual_starting_banks(self):
        records = [{"definition": {"replication_context": "context"}, "summary": {"role": role, "initial_fnv1a64": str(role)}} for role in io.ROLES]
        reference = {}; controller.matched_initialization(records, "context", reference)
        controller.matched_initialization(copy.deepcopy(records), "context", reference)
        changed = copy.deepcopy(records); changed[0]["summary"]["initial_fnv1a64"] = "different"
        with self.assertRaises(ValueError): controller.matched_initialization(changed, "context", reference)
        with self.assertRaises(ValueError): controller.matched_initialization(records, "another-context", {})

class ScoringTests(unittest.TestCase):
    def fixtures(self):
        cases = [{"id": "task", "roles": list(io.ROLES), "success_floor": .5}]
        def candidate(name, worst, damage):
            return {"id": name, "partition": "selection", "outcomes": [
                {"role": role, "case_id": "task", "qualified": True, "teacher_actions": False, "native_updates": 0,
                 "trials": 8, "successes": worst if role == 2 else 8, "performance": damage} for role in io.ROLES]}
        return cases, candidate

    def test_floor_precedes_large_raw_damage(self):
        cases, make = self.fixtures()
        result = scoring.rank([make("big_damage", 0, 100000), make("balanced", 4, 1),
                               {"id": "resource_fault", "fault": "out of commit"}], cases)
        self.assertEqual(result["ranking"][0]["id"], "balanced")
        self.assertEqual(len(result["faults"]), 1)
        self.assertFalse(result["ranking"][1]["floors_passed"])

    def test_holdout_never_selects(self):
        cases, make = self.fixtures()
        candidate = make("sealed", 8, 1); candidate["partition"] = "final-holdout"
        with self.assertRaises(ValueError): scoring.rank([candidate], cases)

    def test_duplicate_or_nonfinite_evidence_rejected(self):
        cases, make = self.fixtures()
        candidate = make("invalid", 8, 1); candidate["outcomes"].append(candidate["outcomes"][0])
        with self.assertRaises(ValueError): scoring.rank([candidate], cases)
        candidate = make("invalid", 8, float("nan"))
        with self.assertRaises(ValueError): scoring.rank([candidate], cases)

class ProtocolTests(unittest.TestCase):
    def test_replication_semantics_distinguish_seed_from_replay(self):
        job = {"graph": "d1-l1-d4", "seed": 836031, "replay_seed": 37}
        semantics = {"initialization_seed": 836031, "initialization_seed_changes_retained_or_identity_coefficients": False,
                     "initialization_seed_controls_new_coefficients": False, "replay_seed": 37,
                     "scope": "Optimization-order confirmation only; independent parents needed"}
        report = {"replication_semantics": semantics, "transfer": {"parent_stages": 0}}
        self.assertEqual(protocol.validate_replication_semantics(report, job), semantics)
        bad = copy.deepcopy(report); bad["replication_semantics"]["initialization_seed_controls_new_coefficients"] = True
        with self.assertRaises(ValueError): protocol.validate_replication_semantics(bad, job)
        bad = copy.deepcopy(report); bad["replication_semantics"]["replay_seed"] = 79
        with self.assertRaises(ValueError): protocol.validate_replication_semantics(bad, job)
        with self.assertRaises(ValueError): protocol.validate_replication_semantics({"transfer": {"parent_stages": 0}}, job)
        self.assertIsNone(protocol.validate_replication_semantics({}, {**job, "replay_seed": 0}))
        growing = {**job, "graph": "d1-l1-d2-l2-d4"}
        added = copy.deepcopy(report); added["transfer"]["parent_stages"] = 1
        added["replication_semantics"]["initialization_seed_controls_new_coefficients"] = True
        protocol.validate_replication_semantics(added, growing)
        added["transfer"]["parent_stages"] = 2
        with self.assertRaises(ValueError): protocol.validate_replication_semantics(added, growing)

    @unittest.skipUnless(os.name == "nt", "Windows C state path")
    def test_replay_order_is_part_of_native_job_identity(self):
        runtime = "C:/Users/aboot/.codex/project-storage/local-state/placeholder-for-new-game/out/nn-canonical-runtime-20261121"
        config = {"seed": 836031, "executable": {"sha256": "exe"}, "activation_treatment_layers": ["D4"],
                  "qualification": {"path": "qualification.json"}, "state_root": runtime + "/growth-test-unused", "runtime_root": runtime,
                  "assets": runtime + "/assets", "output_root": "out/activation-growth-study-20261122", "partitions": {
                  "train": {"corpora_by_role": {"0": []}}, "selection": {"cases_by_role": {"0": [
                  {"scenario": "mount-near", "seed": 1 << 30, "layout": 4, "horizon_seconds": 24}]}}}}
        parent = {"role": 0, "checkpoint": {"path": runtime + "/never-created.f32"}, "receipt": {"path": "parent.json"}}
        parent_document = {"results": [{"class": 0, "configuration": {"dense_neuron_counts": [search.DENSE1]}}]}
        candidate = {"graph": "d1-l1-d4", "dense_counts": {"D1": search.DENSE1, "D4": [0, 0, 0, 0, 384]}}
        with mock.patch.object(protocol.io, "read", return_value=parent_document), mock.patch.object(protocol.io, "verify"), mock.patch.object(protocol, "qualify"):
            standard = protocol.build_job(config, candidate, 0, parent, phase="evaluate")
            shuffled = protocol.build_job({**config, "replay_seed": 37}, candidate, 0, parent, phase="evaluate")
        self.assertEqual(standard["replay_seed"], 0)
        self.assertEqual(shuffled["replay_seed"], 37)
        self.assertNotEqual(standard["id"], shuffled["id"])
        self.assertNotEqual(standard["state_directory"], shuffled["state_directory"])

    @unittest.skipUnless(os.name == "nt", "Windows registered-state path check")
    def test_short_checkpoint_leaf_and_export_path_limit(self):
        root = Path("C:/Users/aboot/.codex/project-storage/local-state/placeholder-for-new-game/out/nn-canonical-runtime-20261121/out/activation-lab-20261120/growth-selected-20261122")
        job_id = "growth-" + "a" * 20 + "-r6-train-selection-" + "b" * 12 + "-winning-export"
        path, proof = protocol.checkpoint_location(root, job_id)
        self.assertEqual(len(path.name), 22)
        self.assertTrue(path.is_relative_to(root))
        self.assertLessEqual(max(proof["path_lengths_utf16"].values()), 240)
        self.assertEqual((path, proof), protocol.checkpoint_location(root, job_id))
        self.assertNotEqual(path, protocol.checkpoint_location(root, job_id + "-other")[0])
        with self.assertRaises(ValueError): protocol.checkpoint_location(root / ("x" * 100), job_id)
        with self.assertRaises(ValueError): protocol.checkpoint_location(root, job_id, 260)
        with self.assertRaises(ValueError): protocol.checkpoint_location(Path("D:/not-state"), job_id)

    def test_oracle_qualification_requires_exact_episode_identity(self):
        graph = "d1-l1-d4"
        case = {"scenario": "mount-near", "seed": (1 << 30) + 70, "layout": 4, "horizon_seconds": 24}
        document = {"schema": "typed-growth-qualification-v1", "passed": True, "executable_sha256": "sha",
                    "supported_graphs": [graph], "checks": {key: True for key in protocol.MATH_CHECKS},
                    "learning_pilot": {"passed": True}, "qualified_cases": [{"scenario": case["scenario"], "role_index": 1,
                    "seed": case["seed"], "layout": 4, "split": "selection", "oracle_passed": True}], "evidence": []}
        protocol.qualify(document, "sha", graph, 1, [case])
        for changed in ({**case, "seed": case["seed"] + 1}, {**case, "layout": 5}):
            with self.assertRaises(protocol.NotQualified): protocol.qualify(document, "sha", graph, 1, [changed])
        with self.assertRaises(protocol.NotQualified): protocol.qualify(document, "sha", graph, 0, [case])
        with self.assertRaises(protocol.NotQualified): protocol.qualify(document, "sha", graph, 1, [case], partition="final-holdout")

    def test_partitions_disjoint(self):
        valid = [{"scenario": "capture", "seed": (1 << 30) + 3, "layout": 4, "horizon_seconds": 24}]
        protocol.partition_cases(valid, "selection")
        invalid = copy.deepcopy(valid); invalid[0]["seed"] = 3
        with self.assertRaises(ValueError): protocol.partition_cases(invalid, "selection")
        invalid = copy.deepcopy(valid); invalid[0]["layout"] = 8
        with self.assertRaises(ValueError): protocol.partition_cases(invalid, "selection")

    def test_matrix_mask_derived_and_freeze_applies_last(self):
        graph = {"recurrent_stages": 2, "matrices": [{"matrix": i, "kind": kind} for i, kind in enumerate((0, 1, 0, 1, 0, 2, 3))]}
        self.assertEqual(protocol.expected_trainable_mask(graph, {"name": "adapt-heads"}), (1 << 4) | (1 << 5) | (1 << 6))
        self.assertEqual(protocol.expected_trainable_mask(graph, {"name": "adapt-new"}), sum(1 << i for i in (2, 3, 4, 5, 6)))
        self.assertEqual(protocol.expected_trainable_mask(graph, {"name": "joint", "trainable_matrix_mask": 127, "freeze_dense1": True}), 126)
        with self.assertRaises(ValueError): protocol.expected_trainable_mask(graph, {"name": "joint", "trainable_matrix_mask": 128})

    def test_passed_flag_alone_is_not_qualification(self):
        with self.assertRaises(ValueError): protocol.qualify({"passed": True}, "hash", "d1-l1-d4", 0, {"capture"})
        with self.assertRaises(protocol.NotQualified): protocol.qualify({"passed": False}, "hash", "d1-l1-d4", 0, {"capture"})

    def test_actual_result_counters_masks_and_policy_failures(self):
        counts = {"D1": search.DENSE1, "D4": [0, 384, 0, 0, 0]}
        job = {"mode": "train", "graph": "d1-l1-d4", "role": 0, "dense_counts": counts,
               "schedule": [{"name": "adapt-heads", "updates": 2}], "partition": "selection", "export_checkpoint": False,
               "cases": [{"scenario": "capture", "seed": 1 << 30, "layout": 4}]}
        shapes = [(0, 768, 13590), (1, 1536, 1152), (0, 384, 384), (2, 26, 384), (3, 410, 384)]
        matrices = []; offset = 0
        for i, (kind, rows, columns) in enumerate(shapes):
            words = 2 * rows * (columns + 1); matrices.append({"matrix": i, "kind": kind, "rows": rows, "columns": columns,
                "real_word_offset": offset, "real_words": words}); offset += words
        graph = {"id": "d1-l1-d4", "dense_counts": counts, "clock_parameters": 0, "input_complex_columns": 13590,
                 "lstm_width": 384, "real_parameters": offset, "recurrent_stages": 1, "matrices": matrices}
        before = [{"matrix": i, "steps": 0, "weights": "unchanged"} for i in range(5)]
        after = copy.deepcopy(before)
        for i in (2, 3, 4): after[i]["steps"] = 2; after[i]["weights"] = "trained"
        report = {"schema": "typed-growth-result-v1", "completed": True, "job": job, "role": 0, "graph": graph,
                  "actual_battleground_loads": 0, "accepted_updates": 2, "rejected_updates": 0, "critic_unchanged": True,
                  "transfer": {"same_class": True, "optimizer_continuation": False}, "phases": [
                      {"name": "adapt-heads", "accepted_updates": 2, "trainable_matrix_mask": 28, "loss_by_update": [1., .5],
                       "frozen_state_unchanged": True, "seconds": 1., "before_state": before, "after_state": after,
                       "delivered_label_coverage": {"rows": 64}}],
                  "replay_protocol": "opening-and-rare-request-windows-v1; two16-row sequences per accepted update",
                  "delivered_training_label_coverage": {"rows": 64}, "distinct_training_rows_exposed": 32,
                  "native_suites": [{"role_index": 0, "scenario": "capture", "seed": 1 << 30, "layout": 4,
                      "split": "selection", "teacher_actions_executed": False, "competency_qualification": True,
                      "accepted_training_updates": 0, "recurrent_continuity_max_error": 0, "passed": False}],
                  "initial_fnv1a64": "0000000000000001", "final_fnv1a64": "0000000000000002", "device": "DirectCompute fixture", "gpu_buffer_bytes": 100, "total_seconds": 2.}
        self.assertFalse(protocol.validate_result(report, job)["native_suites"][0]["passed"])
        semantic_job=copy.deepcopy(job);semantic_job["expected_replay_protocol"]=protocol.SEMANTIC_REPLAY_PROTOCOL
        semantic_report=copy.deepcopy(report);semantic_report["job"]=semantic_job;semantic_report["replay_protocol"]=protocol.SEMANTIC_REPLAY_PROTOCOL
        self.assertEqual(protocol.validate_result(semantic_report,semantic_job)["accepted_gpu_updates"],2)
        wrong=copy.deepcopy(semantic_report);wrong["replay_protocol"]=protocol.LEGACY_REPLAY_PROTOCOL
        with self.assertRaises(ValueError):protocol.validate_result(wrong,semantic_job)
        wrong=copy.deepcopy(report);wrong["replay_protocol"]=protocol.SEMANTIC_REPLAY_PROTOCOL
        with self.assertRaises(ValueError):protocol.validate_result(wrong,job)
        for key, value in (("accepted_updates", 1), ("rejected_updates", 1)):
            bad = copy.deepcopy(report); bad[key] = value
            with self.assertRaises(ValueError): protocol.validate_result(bad, job)
        bad = copy.deepcopy(report); bad["phases"][0]["trainable_matrix_mask"] = 31
        with self.assertRaises(ValueError): protocol.validate_result(bad, job)
        bad = copy.deepcopy(report); bad["phases"][0]["after_state"][0]["steps"] = 1
        with self.assertRaises(ValueError): protocol.validate_result(bad, job)

@unittest.skipUnless(os.environ.get("GROWTH_TEST_ROOT"), "Managed fixture root not supplied")
class IOTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = Path(os.environ["GROWTH_TEST_ROOT"])
        cls.root.mkdir(parents=True, exist_ok=True)

    def setUp(self):
        self.root = type(self).root / (self._testMethodName + "-" + uuid.uuid4().hex)
        self.root.mkdir(parents=True)

    def test_invalid_json_utf8_and_missing_are_not_retried(self):
        bad = self.root / "bad.json"; bad.write_text("{", encoding="utf-8")
        with self.assertRaises(json.JSONDecodeError): io.read(bad)
        bad.write_bytes(b"\xff")
        with self.assertRaises(UnicodeDecodeError): io.read(bad)
        with self.assertRaises(FileNotFoundError): io.read(self.root / "missing.json")

    def test_unique_atomic_writers_and_snapshot_readers(self):
        target = self.root / "concurrent.json"; io.save(target, {"writer": -1, "value": -1})
        errors = []
        def writer(index):
            try:
                for value in range(20): io.save(target, {"writer": index, "value": value})
            except Exception as error: errors.append(error)
        def reader():
            try:
                for _ in range(60):
                    row = io.read(target); self.assertEqual(set(row), {"writer", "value"})
            except Exception as error: errors.append(error)
        threads = [threading.Thread(target=writer, args=(i,)) for i in range(3)] + [threading.Thread(target=reader) for _ in range(3)]
        for thread in threads: thread.start()
        for thread in threads: thread.join()
        self.assertFalse(errors, errors)

    @unittest.skipUnless(os.name == "nt", "Windows sharing contract")
    def test_real_windows_deny_read_retry(self):
        import ctypes
        from ctypes import wintypes as w
        target = self.root / "locked.json"; io.save(target, {"ok": True})
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
        kernel.CreateFileW.restype = w.HANDLE; kernel.CloseHandle.argtypes = [w.HANDLE]
        def locked_handle():
            result = kernel.CreateFileW(str(target), 0x80000000, 0, None, 3, 0x80, None)
            if result == ctypes.c_void_p(-1).value: raise ctypes.WinError(ctypes.get_last_error())
            return result
        handle = io.retry(locked_handle)
        self.assertNotEqual(handle, ctypes.c_void_p(-1).value)
        release = threading.Thread(target=lambda: (time.sleep(.15), kernel.CloseHandle(handle)))
        release.start(); self.assertEqual(io.read(target), {"ok": True}); release.join()

    def test_post_launch_publication_fault_stops_and_waits_without_masking(self):
        root = self.root / "fault-after-launch"; root.mkdir(exist_ok=True)
        control = self.root / "fallback-control"; control.mkdir(exist_ok=True)
        class Child:
            pid = 987
            waited = False
            def poll(self): return 0 if self.waited else None
            def wait(self): self.waited = True; return 0
        child = Child()
        config = {"workers": 3, "output_root": str(root), "control_root": str(control), "deadline_utc": "2099-01-01T00:00:00Z",
                  "executable": {"path": "fake-never-launched.exe"}, "runtime_root": str(root)}
        engine = runner.Runner(config)
        job = {"id": "injected-fault", "role": 0, "output_directory": str(root / "native"), "export_checkpoint": False}
        item = {"job": job, "input_pins": []}
        engine.state = {"jobs": [{"id": job["id"], "state": "queued"}]}
        primary = PermissionError(13, "permanent progress storage failure after launch")
        engine.update = mock.Mock(side_effect=primary)
        original_open = Path.open; original_retry = io.retry
        def opened(path, *args, **kwargs):
            if path == root / "STOP_NEW_JOBS": raise PermissionError(13, "evidence SSD unavailable")
            return original_open(path, *args, **kwargs)
        with mock.patch.object(io, "mutex", return_value=contextlib.nullcontext()), mock.patch.object(io, "native_processes", return_value=[]), \
             mock.patch.object(io, "commit_available", return_value=100 * io.GIB), mock.patch.object(io, "verify"), \
             mock.patch.object(runner.subprocess, "Popen", return_value=child) as launch, \
             mock.patch.object(Path, "open", opened), mock.patch.object(io, "retry", side_effect=lambda action, timeout=3.: original_retry(action, timeout=.05)):
            with self.assertRaises(PermissionError) as caught: engine.work(item)
        self.assertIs(caught.exception, primary)
        self.assertEqual(launch.call_count, 1)
        self.assertTrue(child.waited)
        self.assertTrue(engine.abort.is_set())
        self.assertTrue((control / "STOP_NEW_JOBS").exists())
        self.assertIn("permanent progress storage failure", engine.state["jobs"][0]["error"])

    def test_controller_logging_failure_preserves_original_fault(self):
        plan = self.root / "fake-plan.json"; io.save(plan, {})
        fake = mock.Mock(); fake.output = self.root; fake.plan = {"control_root": str(self.root)}; fake.state = {}
        primary = RuntimeError("original controller fault")
        fake.execute.side_effect = primary; fake.update.side_effect = PermissionError("logging also failed")
        with mock.patch.object(controller, "Controller", return_value=fake), mock.patch.object(io, "mutex", return_value=contextlib.nullcontext()), \
             mock.patch.object(io, "boundary_stop") as stop, mock.patch("sys.argv", ["controller", "--plan", str(plan), "--execute"]):
            with self.assertRaises(RuntimeError) as caught: controller.main()
        self.assertIs(caught.exception, primary); self.assertTrue(stop.called)

if __name__ == "__main__": unittest.main()
