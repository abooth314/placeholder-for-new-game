"""Pilot-only preparation checks; no native process or C state is created."""
import copy
import unittest
from unittest import mock
from . import common as io, protocol
from . import run_pilot_batch as pilot

class PilotTests(unittest.TestCase):
    def test_matched_six_class_physical_geometry_is_checked(self):
        rows=[{"split":"train","scenario":"mount-near","seed":7,"layout":0,"physical_recipe":{
            "requested_geometry_fnv1a64":"requested","admitted_geometry_fnv1a64":"admitted"}}]
        reference={};pilot.matched_geometry(rows,reference);pilot.matched_geometry(copy.deepcopy(rows),reference)
        changed=copy.deepcopy(rows);changed[0]["physical_recipe"]["admitted_geometry_fnv1a64"]="different"
        with self.assertRaises(ValueError):pilot.matched_geometry(changed,reference)

    def test_first_archer_subset_never_selects_conditional256(self):
        universe=[{"job":{"role":role,"id":f"{profile}-{role}-{u}"},"pilot_profile":profile,"pilot_updates":u}
                  for profile in ("linear-control","five-way-mix") for role in io.ROLES for u in (0,128,256)]
        selected=pilot.selected_jobs(universe,[1],[("linear-control",0),("linear-control",128),("five-way-mix",128)])
        self.assertEqual([row["job"]["id"] for row in selected],["linear-control-1-0","linear-control-1-128","five-way-mix-1-128"])
        self.assertTrue(all(row["pilot_updates"]!=256 for row in selected))

    def test_pilot_math_fixture_pass_is_not_sweep_admission(self):
        case={"scenario":"mount-near","seed":1<<30,"layout":4,"horizon_seconds":24}
        document={"schema":"typed-growth-qualification-v1","passed":True,"executable_sha256":"exe","supported_graphs":["d1-l1-d4"],
            "checks":{k:True for k in protocol.MATH_CHECKS},"learning_pilot":{"passed":False},"evidence":[],
            "qualified_cases":[{"scenario":"mount-near","role_index":1,"seed":1<<30,"layout":4,"split":"selection","oracle_passed":True}]}
        protocol.qualify(document,"exe","d1-l1-d4",1,[case],require_pilot=False)
        with self.assertRaises(protocol.NotQualified):protocol.qualify(document,"exe","d1-l1-d4",1,[case])

    def test_bounded_definition_schedule_and_no_export(self):
        config={"qualification":{"path":"fake-pilot-proof.json"},"source_pins":[],"executable":{"path":"fake.exe"},"seed":836031,
                "retention_corpora_by_role":{"1":[]},"expected_replay_protocol":pilot.REPLAY_PROTOCOL,
                "partitions":{"train":{"corpora_by_role":{"1":[]}},"selection":{"cases_by_role":{"1":[]}}}}
        parent={"role":1,"checkpoint":{"path":"not-created.f32"},"receipt":{"path":"parent.json"}};parents={"1":parent}
        plan={"profiles":{"linear-control":{"D1":[48,592,0,128,0],"D4":[0,0,0,0,384]}}}
        calls=[]
        def build(current,candidate,role,parent,**options):
            calls.append((copy.deepcopy(current),options))
            return {"role":role,"id":str(len(calls)),"expected_replay_protocol":pilot.REPLAY_PROTOCOL}
        with mock.patch.object(pilot.protocol,"build_job",side_effect=build),mock.patch.object(pilot.io,"read",return_value={"evidence":[]}):
            definitions=pilot.build_definitions(config,parents,plan,[1],["linear-control"],[0,128,256])
        self.assertEqual(len(definitions),3)
        self.assertTrue(all(options["export"] is False for _,options in calls))
        self.assertEqual([options["phase"] for _,options in calls],["evaluate","train","train"])
        for current,_ in calls[1:]:
            self.assertTrue(current["schedule"][0]["freeze_dense1"])
            self.assertFalse(current["schedule"][1]["freeze_dense1"])
        self.assertEqual([sum(p["updates"] for p in current["schedule"]) for current,_ in calls],[0,128,256])

    def test_wrong_replay_protocol_cannot_build_a_training_pilot(self):
        config={"qualification":{"path":"q"},"source_pins":[],"executable":{},"seed":836031,
                "retention_corpora_by_role":{"1":[]},"partitions":{"train":{"corpora_by_role":{"1":[]}},"selection":{"cases_by_role":{"1":[]}}}}
        parents={"1":{"checkpoint":{},"receipt":{}}};plan={"profiles":{"linear-control":{"D1":[48,592,0,128,0],"D4":[0,0,0,0,384]}}}
        with mock.patch.object(pilot.protocol,"build_job",return_value={"expected_replay_protocol":"old"}):
            with self.assertRaises(ValueError):pilot.build_definitions(config,parents,plan,[1],["linear-control"],[128])

if __name__=="__main__":unittest.main()
