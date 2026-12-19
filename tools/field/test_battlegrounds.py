"""The validation boundary between an early lead and a finished win."""
import json
from io import BytesIO
from pathlib import Path
import unittest
from unittest.mock import MagicMock

from battlegrounds import audit, check_flights, native_receipts, paired
from match_report import check_pairs
from request_comparison import route_identity, summarize


class BattlegroundReceipts(unittest.TestCase):
    def test_route_setup_time_is_not_a_change_of_opening(self):
        base = dict(requested="cpu", device="", nodes=40156, goals=5, verified=0,
                    setup=.08, device_wait=.01, solve=.012, reference=.02)
        key = route_identity(base)
        self.assertEqual(key,route_identity(dict(base,setup=.07,device_wait=0,solve=.013,reference=.021)))
        for patch in (dict(nodes=40157),dict(device="other"),dict(verified=1),dict(goals=4),dict(extra=2)):
            self.assertNotEqual(key,route_identity({**base,**patch}))

    def test_requests_pair_outcomes_then_group_colors(self):
        win = dict(result="W", scores=[2000,1700], kills=[31,42], complete=True, consult={"asked":9})
        loss = dict(result="L", scores=[1680,2000], kills=[64,38], complete=True, consult={})
        early = dict(win, complete=False, result="unfinished")
        rows = [dict(seed=3,normal=win,silent=loss), dict(seed=3,normal=loss,silent=win),
                dict(seed=7,normal=win,silent=loss), dict(seed=7,normal=win,silent=loss)]
        score = summarize(rows)
        self.assertEqual(score["normal_only"],3)
        self.assertEqual(score["silent_only"],1)
        self.assertEqual((score["openings_better"],score["openings_worse"]),(1,0))
        self.assertEqual(score["sign_test"],1.)
        rows.append(dict(seed=12,normal=early,silent=loss))
        score = summarize(rows)
        self.assertEqual(score["paired"],4)
        self.assertEqual(score["unfinished"],1)
        self.assertIsNone(score["sign_test"])

    def setUp(self):
        self.cases=paired([Path("roster")],[0],30,False)
        self.identity={self.cases[0]["models"]:dict(roster="345")}
        self.rows=[]
        for i,case in enumerate(self.cases):
            common=dict(case=i,side=case["side"],fast=True)
            self.rows.append(dict(**common,tick=0,lineup_seed=0,roster="345"))
            step=1 if not i else -1
            for tick in (450,900):
                self.rows.append(dict(**common,tick=tick,final=tick==900,complete=i==1 and tick==900,
                    muster=[15,15],controllers=[15,16],errors=0,lua_errors=0,
                    policies=[[],["coppermere:scripted"]][::step],
                    learned_samples=[120,0][::step],scripted_samples=[0,180][::step],
                    field=dict(inferences=30,missed=0,updates=0,roster="345",information=dict(unbound=0)),
                    kills=[1,0],damage=[10.,1.],defenses=[0,1],captures=[3,1],
                    scores=[100,75],world_digest="900"))

    def verify(self):
        return audit(map(json.dumps,self.rows),self.cases,self.identity)

    def test_exit_status_survives_incomplete_batch(self):
        log,dest=BytesIO(),MagicMock()
        worker=MagicMock(stdout=BytesIO(b'{"case":0}\n'))
        worker.wait.return_value=7
        stream=native_receipts(worker,log,dest)
        self.assertEqual(next(stream),b'{"case":0}\n')
        with self.assertRaisesRegex(RuntimeError,"0x00000007"):
            next(stream)
        self.assertEqual(log.getvalue(),b'{"case":0}\n')
        status=dest.__truediv__.return_value.write_text.call_args.args[0]
        self.assertEqual(json.loads(status)["rows"],1)
        self.rows.pop()
        with self.assertRaisesRegex(ValueError,"1: 450"):
            self.verify()

    def test_gulch(self):
        for case in self.cases:
            case["mode"]="gulch"
        for row in self.rows:
            if not row["tick"]:continue
            i=row["case"]
            row.update(muster=[10,10],controllers=[10,12],native_samples=[0,0],recovery=[4,0,3,1,0,0,0],
                       shots=0,flights=[{},{}],takes=[1,4],returns=[3,0],scores=[0,3])
            row["policies"][1-i]=["core:scripted"]
        first,last=self.verify()
        self.assertEqual(first["result"],"unfinished")
        self.assertEqual((last["result"],last["takes"],last["returns"]),("W",[4,1],[0,3]))
        self.rows[-1]["native_samples"][0]=1
        with self.assertRaisesRegex(ValueError,"Gulch"):
            self.verify()
        self.rows[-1]["native_samples"][0]=0
        self.rows[-1]["recovery"][1]=9
        with self.assertRaisesRegex(ValueError,"Gulch"):
            self.verify()

    def test_shot_counts(self):
        # A live arrow is neither a miss nor a second release. A hit on
        # somebody else must not count as a hit on the intended actor.
        b = dict(launched=6, resolved=5, flying=1, hit=2, on_focus=1, known=5,
                 miss=1, shield=1, expired=1, moving=4, moving_hit=1)
        zero = {key:0 for key in b}
        rows = [{"core:archer/arrow":[b]+[zero]*5}, {}]
        check_flights(rows, 6)
        for k, v in (("on_focus",3), ("known",3), ("moving_hit",0), ("moving",6),
                     ("flying",0), ("miss",2), ("shield",-1), ("hit",True)):
            with self.subTest(k=k), self.assertRaises(ValueError):
                check_flights([{"core:archer/arrow":[dict(b, **{k:v})]+[zero]*5}, {}], 6)
        with self.assertRaises(ValueError):
            check_flights(rows, 7)
        with self.assertRaises(ValueError):
            check_flights([{}, {"core:archer/arrow":[zero]*5+[b]}], 6)

    def test_relative_result(self):
        blue,red=self.verify()
        self.assertEqual(blue["result"],"unfinished")
        self.assertEqual(red["scores"],[75,100])
        self.assertEqual(red["kills"],[0,1])
        self.assertEqual(red["result"],"L")

    def test_report_requires_balanced_teams_and_seeds(self):
        rows=paired([Path("first"),Path("second")],[0,97],60,False)
        self.assertEqual(check_pairs(rows),"coppermere")
        for bad in (rows[:-1],rows[2:],rows+rows[0:2],[],rows[:-1]+[dict(rows[-1],seconds=90)]):
            with self.assertRaises(ValueError):
                check_pairs(bad)

    def test_no_missing_or_duplicated_rows(self):
        for i in range(len(self.rows)):
            with self.subTest(i=i):
                with self.assertRaises(ValueError):
                    audit(map(json.dumps,self.rows[:i]+self.rows[i+1:]),self.cases,self.identity)
                with self.assertRaises(ValueError):
                    audit(map(json.dumps,self.rows[:i]+self.rows[i:i+1]+self.rows[i:]),self.cases,self.identity)

    def test_guard_identity_and_coverage(self):
        for key,value in [("policies",[[],["core:scripted"]]),("fast",False),("muster",[14,15]),
                          ("side","red"),("controllers",[15,12]),("errors",1),("lua_errors",1),
                          ("scripted_samples",[1,15]),("learned_samples",[0,0])]:
            with self.subTest(key=key):
                old=self.rows[2][key]
                self.rows[2][key]=value
                with self.assertRaises(ValueError):
                    self.verify()
                self.rows[2][key]=old
        self.rows[1]["field"]["roster"]="346"
        with self.assertRaises(ValueError):
            self.verify()
