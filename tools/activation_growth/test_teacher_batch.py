"""Python-only teacher adapter checks; native Popen is mocked in fault tests."""
import contextlib
import copy
import os
from pathlib import Path
import unittest
from unittest import mock
import uuid
from . import common as io
from . import run_teacher_batch as batch

def fixture(passed=True):
    case={"scenario":"mount-near","seed":1074111969,"layout":4,"horizon_seconds":24}
    job={"schema":"typed-growth-job-v1","id":"teacher-test-r1","mode":"qualify","role":1,"partition":"selection","cases":[case],"assets":"assets"}
    episode={"role_index":1,"scenario":case["scenario"],"seed":case["seed"],"layout":4,"split":"selection","seconds":24,
             "teacher_actions_executed":True,"accepted_training_updates":0,"rejected_training_updates":0,"recurrent_continuity_max_error":0,
             "initial_incoming_memory_max_abs":0,"missed_native_decisions":0,"passed":passed,
             "physical_recipe":{"schema":"typed-microarena-physical-v2","seed":case["seed"],"layout":4,"scenario":case["scenario"],
                 "admission":{"passed":True},"requested_geometry_fnv1a64":"a","admitted_geometry_fnv1a64":"b"}}
    report={"schema":"typed-growth-result-v1","completed":True,"job":copy.deepcopy(job),"role":1,"mode":"qualify","training_launched":False,
            "fixture_qualification_passed":passed,"teacher_episodes":[episode],"total_seconds":1}
    return job,report,{"fields":{"schema":"typed-microarena-physical-v2"},"by_scenario":{}}

class TeacherValidationTests(unittest.TestCase):
    def test_unsolved_is_completed_exit2_without_policy_score(self):
        job,report,recipe=fixture(False)
        result=batch.validate_teacher(report,job,2,recipe)
        self.assertTrue(result["completed_unsolved"]);self.assertIsNone(result["policy_score"])
        for code in (0,1):
            with self.assertRaises(ValueError):batch.validate_teacher(report,job,code,recipe)

    def test_case_identity_state_and_recipe_fail_closed(self):
        job,report,recipe=fixture()
        batch.validate_teacher(report,job,0,recipe)
        for key,value in (("seed",0),("role_index",2),("initial_incoming_memory_max_abs",.125),("accepted_training_updates",1)):
            bad=copy.deepcopy(report);bad["teacher_episodes"][0][key]=value
            with self.assertRaises(ValueError):batch.validate_teacher(bad,job,0,recipe)
        bad=copy.deepcopy(report);bad["teacher_episodes"][0]["physical_recipe"]["recipe_revision"]="next"
        with self.assertRaises(ValueError):batch.validate_teacher(bad,job,0,recipe)
        recipe["by_scenario"]={"mount-near":{"recipe_revision":"next"}}
        batch.validate_teacher(bad,job,0,recipe)
        bad["teacher_episodes"][0]["physical_recipe"]["schema"]="new-schema"
        with self.assertRaises(ValueError):batch.validate_teacher(bad,job,0,recipe)
        recipe["by_scenario"]["mount-near"]["schema"]="new-schema"
        batch.validate_teacher(bad,job,0,recipe)

    def test_physical_pending_growth_and_reserve(self):
        active=[{"pid":1,"budget":3*io.GIB,"resident":int(2.6*io.GIB)}]
        self.assertTrue(batch.physical_gate(int(6.4*io.GIB),3*io.GIB,active)["allowed"])
        active[0]["budget"]=4*io.GIB
        self.assertFalse(batch.physical_gate(int(6.4*io.GIB),4*io.GIB,active)["allowed"])
        self.assertFalse(batch.physical_gate(4*io.GIB,3*io.GIB,[])["allowed"])

    def test_oracle_revision_requires_explicit_exact_binding(self):
        job,report,recipe=fixture();report["teacher_episodes"][0]["oracle_revision"]="typed-microarena-oracle-v2-retained-exit"
        with self.assertRaises(ValueError):batch.validate_teacher(report,job,0,recipe)
        recipe["oracle_revision"]="typed-microarena-oracle-v2-retained-exit"
        batch.validate_teacher(report,job,0,recipe)
        report["teacher_episodes"][0]["oracle_revision"]="another-oracle"
        with self.assertRaises(ValueError):batch.validate_teacher(report,job,0,recipe)

@unittest.skipUnless(os.environ.get("GROWTH_TEST_ROOT"),"Managed fixtures required")
class TeacherIOTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(os.environ["GROWTH_TEST_ROOT"])/("teacher-"+uuid.uuid4().hex);self.root.mkdir(parents=True)
        control=self.root/"control";control.mkdir()
        self.engine=batch.TeacherRunner({"output_root":str(self.root/"launcher"),"control_root":str(control),"runtime_root":str(self.root),
                                         "deadline_utc":"2099-01-01T00:00:00Z","workers":1})

    def artifacts(self):
        job,report,recipe=fixture();job["output_directory"]=str(self.root/"native");report["job"]=copy.deepcopy(job)
        executable=self.root/"fake-not-launched.exe";executable.write_bytes(b"not launched")
        item={"job":job,"executable":io.identity(executable),"input_pins":[],"required_recipe":recipe}
        path=self.engine.output/"native-jobs"/(job["id"]+".json");io.save(path,job)
        io.save(Path(job["output_directory"])/"results.json",report)
        log=self.engine.output/"logs"/(job["id"]+".log");log.parent.mkdir();log.write_text("fake native output",encoding="utf-8")
        io.save(self.engine.output/"processes"/(job["id"]+".json"),{"pid":123,"command":[item["executable"]["path"],"--growth-job",str(path)],"exit_code":0,
                "actual_child_elapsed_seconds":1,"actual_process_cpu_seconds":.5,"peak_working_set_bytes":1234})
        return item

    def test_complete_receipt_revalidation_is_byte_immutable(self):
        item=self.artifacts();first=self.engine.commit_teacher(item)
        path=self.engine.output/"receipts"/(item["job"]["id"]+".json");before=path.read_bytes()
        self.assertEqual(first,self.engine.commit_teacher(item));self.assertEqual(before,path.read_bytes())
        report=io.read(Path(item["job"]["output_directory"])/"results.json");report["teacher_episodes"][0]["seed"]=0
        io.save(Path(item["job"]["output_directory"])/"results.json",report)
        with self.assertRaises(ValueError):self.engine.commit_teacher(item)
        self.assertEqual(before,path.read_bytes())

    def test_external_results_without_exit_evidence_are_not_adopted(self):
        item=self.artifacts();path=self.engine.output/"processes"/(item["job"]["id"]+".json")
        path.rename(path.with_suffix(".untrusted-evidence.json"))
        with self.assertRaises(FileNotFoundError):self.engine.commit_teacher(item)

    def test_post_popen_permanent_logging_fault_waits_and_preserves_error(self):
        job,_,recipe=fixture();job["output_directory"]=str(self.root/"never-created-native")
        executable=self.root/"fake.exe";executable.write_bytes(b"not launched")
        item={"job":job,"executable":io.identity(executable),"input_pins":[],"required_recipe":recipe}
        self.engine.state={"batch":"fake","jobs":[{"id":job["id"],"role":1,"state":"queued"}]}
        primary=OSError("permanent publication fault")
        class Child:
            pid=98765;returncode=None;waited=False
            def poll(self):return self.returncode
            def wait(self):self.waited=True;self.returncode=0;return 0
        child=Child()
        with mock.patch.object(batch.io,"mutex",side_effect=lambda *a,**k:contextlib.nullcontext()), mock.patch.object(batch.io,"native_processes",return_value=[]), \
             mock.patch.object(batch.io,"commit_available",return_value=32*io.GIB), mock.patch.object(batch,"physical_available",return_value=16*io.GIB), \
             mock.patch.object(batch.subprocess,"Popen",return_value=child) as launched, mock.patch.object(self.engine,"update",side_effect=primary):
            with self.assertRaises(OSError) as caught:self.engine.work(item)
        self.assertIs(caught.exception,primary);self.assertTrue(child.waited);self.assertTrue(self.engine.abort.is_set());launched.assert_called_once()
        self.assertTrue((self.engine.output/"STOP_NEW_JOBS").exists())

if __name__=="__main__":unittest.main()
