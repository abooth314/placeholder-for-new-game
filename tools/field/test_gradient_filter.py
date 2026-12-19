"""Small deterministic controls for the paired optimizer experiment."""
import math
import struct
import unittest
from types import SimpleNamespace

import torch

from gradient_filter import Grokfast
from optimizer_pair import ARMS, FRACTIONS, Update, fit_pair, milestones, paired_models
from field_net import ordered_parameters
from optimizer_report import paired, area, standalone
from optimizer_swap import transfer
from optimizer_lesson import compare_lessons, transplant
from layout import MAGIC, digest, head_slice


class FilterTests(unittest.TestCase):
    def test_lesson_pairs_by_seed_with_shuffled_records(self):
        def row(seed,arm,wins):
            return dict(seed=seed,arm=arm,percent=100,scores={"duel":dict(fights=10,wins=wins)})
        before = dict(plan=dict(seeds=[123,876],fractions=[100]),
                      records=[row(s,a,i+2) for a in ARMS for i,s in enumerate((123,876))])
        after = dict(records=[row(s,a,7-i) for a in reversed(ARMS) for i,s in enumerate((876,123))])
        result = compare_lessons(before,after)
        self.assertEqual(result["100-regular"]["differences"],[4,4])
        self.assertEqual(result["100-grokfast"]["rate"]["ahead"],2)
        with self.assertRaises(ValueError):
            compare_lessons(before,dict(records=after["records"][:-1]))
        after["records"][-1]["scores"]["duel"]["fights"]+=1
        with self.assertRaises(ValueError):
            compare_lessons(before,after)

    def test_revised_lesson_changes_only_skill_parameters_and_digest(self):
        suffix = struct.pack("<f",.125)*71418
        buf = struct.pack("<8sIIIIQ",MAGIC,22,1,7241,71418,digest(suffix))+suffix
        bounds = head_slice("skill")
        start,end = 32+4*bounds.start,32+4*bounds.stop
        self.assertEqual(transplant(buf,7241,buf[start:end]),buf)
        layer = bytes(end-start)
        updated = transplant(buf,7241,layer)
        self.assertEqual(int.from_bytes(updated[24:32],"little"),digest(updated[32:]))
        self.assertEqual((updated[:24],updated[32:start],updated[start:end],updated[end:]),
                         (buf[:24],buf[32:start],layer,buf[end:]))
        with self.assertRaises(ValueError):
            transplant(buf,7242,layer)
        with self.assertRaises(ValueError):
            transplant(buf,7241,layer[1:])

    def test_duel_uses_team_identity_even_in_reverse(self):
        from optimizer_duels import sides
        field={"team":0,"role":1}
        rival={"team":1,"role":6}
        for participants in ([field,rival],[rival,field]):
            self.assertEqual(sides({"participants":participants}),(field,rival))
        with self.assertRaises(ValueError):
            sides({"participants":[field,field]})

    def test_wall_clock_requires_both_exact_final_models(self):
        import io,json
        from pathlib import Path
        from unittest.mock import patch
        trials=[]
        records=[{"seed":7,"checks":{a+"-100":{"sha256":a} for a in ARMS}}]
        fits=[]
        for a in ARMS:
            trials.append(dict(seed=7,tag=a,arm=a,seconds=2.,optimizer_seconds=1.,
                               identical=True,expected=a,actual=a,initial="first"))
            fits.append(json.dumps(dict(device="cpu",seed=7,role=1,initial="first",
                command=["--grokfast"] if a=="grokfast" else [],file={"sha256":a},
                modules={"track":{"seconds":1.}})).encode())
        def check():
            raw=io.StringIO("\n".join(map(json.dumps,trials)))
            with patch.object(Path,"open",return_value=raw),patch.object(Path,"read_bytes",side_effect=fits):
                return standalone(Path("times"),records)
        self.assertEqual(len(check()),2)
        trials[1]["actual"]="wrong"
        with self.assertRaises(ValueError):check()
        trials.pop()
        with self.assertRaises(ValueError):check()

    def test_pair_is_the_unit_and_uses_actual_steps(self):
        report=paired([.5,-.5])
        self.assertEqual([report[k] for k in ("mean","ahead","behind","two_sided_sign_flip")],[0.,1,1,1.])
        self.assertAlmostEqual(area([0,5,100],[0,1,1]),.975)
        with self.assertRaises(ValueError):
            area([1,100],[0,1])

    def test_only_donor_module_moves(self):
        _,models=paired_models(55401)
        a,b=models.values()
        with torch.no_grad():
            for p in b.parameters():p.add_(.25)
        swap=transfer(a,b,"track")
        self.assertTrue(torch.equal(swap["track"].l1.weight,b["track"].l1.weight))
        self.assertTrue(torch.equal(swap["fight"].l1.weight,a["fight"].l1.weight))

    def test_average_uses_the_raw_first_gradient(self):
        p=torch.nn.Parameter(torch.zeros(2))
        q=torch.nn.Parameter(torch.zeros(1))
        f=Grokfast([p,q])
        p.grad=torch.tensor([1.,-2.])
        q.grad=torch.tensor([.5])
        f.apply()
        self.assertEqual(p.grad.tolist(),[3.,-6.])
        self.assertEqual(f.average[0].tolist(),[1.,-2.])
        p.grad=torch.tensor([-1.,3.])
        q.grad=torch.tensor([0.])
        f.apply()
        torch.testing.assert_close(f.average[0],torch.tensor([.96,-1.90]))
        torch.testing.assert_close(p.grad,torch.tensor([.92,-.80]))
        torch.testing.assert_close(q.grad,torch.tensor([.98]))
        self.assertNotEqual(f.average[0].data_ptr(),p.grad.data_ptr())

    def test_gain_zero_recovers_plain_training(self):
        initial,models=paired_models(775067)
        a,b=[Update(models[k]["track"],"track",.006,False,k=="grokfast",.98,0.) for k in ARMS]
        for i in range(7):
            X,Y=torch.randn(32,12),torch.randn(32,2)
            self.assertTrue(torch.equal(a.update(X,Y),b.update(X,Y)))
        self.assertEqual(a.count(),{7})
        self.assertEqual(b.count(),{7})
        for param,u,v in zip(ordered_parameters(initial),*(ordered_parameters(m) for m in models.values()),strict=True):
            self.assertTrue(torch.equal(u,v))
            self.assertNotEqual(param.data_ptr(),v.data_ptr())

    def test_invalid_average(self):
        for decay,gain in ((1.,2.),(-1.,2.),(.9,-1.),(math.nan,2.),(.9,math.inf)):
            with self.assertRaises(ValueError):Grokfast([],decay,gain)
        with self.assertRaises(ValueError):
            Grokfast([torch.nn.Parameter(torch.ones(1))]).apply()

    def test_matched_snapshots_and_arm_order(self):
        import copy
        torch.set_num_threads(1)
        records=[]
        for reverse in (False,True):
            initial,models=paired_models(710093)
            opt=SimpleNamespace(device=torch.device("cpu"),data_seed=1217,batch=32,
                                bow="steady",decay=.98,gain=2.)
            store={(a,p):{"track":copy.deepcopy(initial["track"])} for a in ARMS for p in FRACTIONS}
            records.append(fit_pair(opt,models,"track",500,store,reverse)["checks"])
        self.assertEqual(records[0],records[1])
        self.assertEqual({p:row["step"] for p,row in records[0].items()},
                         {p:step for step,p in milestones(500).items()})
        self.assertEqual(records[0][0]["regular"],records[0][0]["grokfast"])
        self.assertNotEqual(records[0][100]["regular"]["parameters"],records[0][100]["grokfast"]["parameters"])
        self.assertEqual(len({row["batch_sha256"] for step,row in records[0].items() if step}),len(FRACTIONS)-1)


if __name__=="__main__":
    unittest.main()
