"""Fast, in-memory checks of Field training boundaries. Does not launch the game."""
import json
import math
from pathlib import Path
from types import SimpleNamespace
import unittest

import numpy as np
import torch
import exchange
import skill_lessons
import lessons
import tactics

from checks import schedule
from compose import ablate, merge, retain_row, silence_row
from evolve import SQUAD_MODES, scenarios, grade, select_finalist
from field_net import make_model, ordered_parameters, radial
from layout import BASE, EXTRA, EXTRAS, OFFSETS, ROLES, VERSION
from receipts import comparisons, sweep_coverage
from replay import ground, validate_run
from search_space import dimensions, propose, response
from simulator import paired_digest,case_batch,case_groups


class TrainingTests(unittest.TestCase):
    def test_report_freshness_and_relief(self):
        q = torch.zeros(5,16)
        q[:,1] = 1.
        q[1:,2] = 1.
        q[1:,3] = torch.tensor([.55,.9,.9,.65])
        q[3,9] = 1.
        q[4,4] = 1.
        bids = tactics.consultation(q,torch.zeros(5,1),"renewal")
        self.assertEqual((bids[:,0]>0).tolist(),[True,False,True,False,True])
        x = torch.zeros(4,48)
        x[1:3,14] = 1.  # another pilot has arrived
        x[2,9] = 1.     # there is already a pair
        x[3,35] = 1.    # alarm without a volunteer
        y = tactics.reinforcement(x,torch.zeros(4,4),1,"relief")
        self.assertGreater(y[1,0],y[2,0])
        self.assertGreater(y[3,0],y[0,0])
        self.assertFalse(y[:,2:].count_nonzero())

    def test_bundled_graph_matches_training_and_launcher(self):
        root = Path(__file__).resolve().parents[2]
        manifest = root / "assets/core/combat-models/field/roster.json"
        graph = json.loads(manifest.read_text(encoding="utf-8-sig"))
        self.assertEqual(graph["format"], VERSION)
        self.assertEqual(graph["parameters_per_role"], BASE + EXTRAS)
        self.assertEqual([bank["role"] for bank in graph["banks"]], list(ROLES))

    def test_charge_control_does_not_reward_spell_splash(self):
        for _,changes in dimensions("charge",3):
            for role,index,_ in changes:
                self.assertEqual(role,3)
                self.assertIn(index,{response(o,i) for o in (8,10,12) for i in [None,*range(64)]})
        row=dict(task="marks",role=3,experiment="marks-armed-post-charge",first_hit=75,
                 score=dict(hits=2,projectile_hits=2,resolved=4,bolt_hit_damage_before_mitigation=46.),
                 setup=dict(post=True),damage=46.)
        initial=grade(row)
        row["damage"]=240.
        self.assertEqual(grade(row),initial)
        row["score"]["bolt_hit_damage_before_mitigation"]=72.
        self.assertGreater(grade(row),initial)
        cases=scenarios(np.random.default_rng(39),"charge",3,1,True)
        self.assertEqual(case_batch(cases,[],4)["role"],3)
        self.assertTrue(all(name.endswith("-charge") for name,*_ in cases))

    def test_stabilization_controls_and_yaw_only(self):
        rows = dimensions("stabilize",3)
        self.assertGreater(len(rows), 0)
        for _,changes in rows:
            for role,index,_ in changes:
                self.assertEqual(role,3)
                self.assertIn(index-OFFSETS["stabilize"], range(32))
        for full in (False,True):
            cases=scenarios(np.random.default_rng(38),"stabilize",3,2,full)
            self.assertEqual(case_batch(cases,[],4)["role"],3)
            self.assertTrue(any("perch" in name for name,*_ in cases))
            self.assertTrue(any("drift" in name for name,*_ in cases))
            for name,role,seed,n in cases:
                if name.startswith("marks-armed-") and "-wing-" not in name:
                    self.assertIn((name.replace("armed-","armed-wing-"),role,seed,n),cases)

    def test_cast_control_pairs_and_yaw_only(self):
        for _,changes in dimensions("cast",3):
            for role,index,_ in changes:
                self.assertEqual(role,3)
                self.assertTrue(any(0<=index-OFFSETS[k]<EXTRA[k][0]
                                    for k in ("trajectory","maneuver","response")))
        for full in (False,True):
            cases=scenarios(np.random.default_rng(820),"cast",3,2,full)
            self.assertEqual(case_batch(cases,[],4)["role"],3)
            self.assertGreaterEqual(len(cases),8)
            for a,b in zip(cases[::2],cases[1::2]):
                self.assertEqual(a[0],b[0].replace("-wing",""))
                self.assertEqual(a[1:],b[1:])
                if "drift" in a[0]:
                    self.assertTrue(a[0].startswith("marks-drift-"))

    def test_bolt_calibration_keeps_skills_and_separates_projectile_damage(self):
        for _,changes in dimensions("bolt",3):
            for role,index,scale in changes:
                self.assertEqual(role,3)
                self.assertTrue(any(0<=index-OFFSETS[k]<2*EXTRA[k][0] for k in ("trajectory","adaptation")))
        cases=scenarios(np.random.default_rng(818),"bolt",3,2,True)
        self.assertTrue(any("armed" in t for t,*_ in cases))
        self.assertEqual(case_batch(cases,[],4)["role"],3)
        row={"task":"marks","role":3,"score":dict(hits=1,moving_hits=1,projectile_hits=1,resolved=5),
             "first_hit":31,"damage":22}
        self.assertEqual(grade(row),grade({**row,"damage":300}))
        self.assertGreater(grade(row),grade({**row,"score":dict(hits=0)}))

    def test_silent_requests_keep_goal_and_travel_outputs(self):
        original=torch.arange(1,1+BASE+EXTRAS,dtype=torch.float)
        edited=original.clone()
        expected=[]
        for layer,row in (("consult",0),("patrol",2)):
            width,height=EXTRA[layer]
            start=BASE+OFFSETS[layer]
            report=silence_row(edited,layer,row)
            self.assertEqual(report["silenced"],width+1)
            expected.extend(range(start+width*row,start+width*(row+1)))
            expected.append(start+width*height+row)
        self.assertEqual(torch.where(edited!=original)[0].tolist(),expected)
        self.assertTrue((edited[expected]==0).all())
        for layer,row in (("patrol",3),("consult",-1),("skill",1)):
            with self.assertRaises(ValueError):
                silence_row(edited,layer,row)

    def test_preserve_only_one_residual_row_and_bias(self):
        original=torch.arange(BASE+EXTRAS,dtype=torch.float)
        edited=original+1
        start=BASE+OFFSETS["exchange"]
        result=retain_row(original,edited,"exchange",4)
        self.assertEqual(result["restored"],193)
        expected=list(range(start+4*192,start+5*192))+[start+25*192+4]
        self.assertEqual(torch.where(edited==original)[0].tolist(),expected)
        for name,row in (("fight",0),("exchange",25),("relay",-1)):
            with self.assertRaises(ValueError):retain_row(original,edited,name,row)

    def test_short_archery_search_cannot_change_long_range_actions(self):
        for cue,mode in enumerate(exchange.MODES):
            edits=exchange.dimensions(mode,1,tight=True)
            self.assertGreater(len(edits),12)
            for _,updates in edits:
                for role,index,scale in updates:
                    row,col=divmod(index-OFFSETS["exchange"],192)
                    self.assertEqual(role,1)
                    self.assertEqual(col//32,cue)
                    self.assertIn(col%32,(1,2,19,29))
                    self.assertIn(row,(0,1,2,3,4,5,8,10))
                    self.assertGreater(scale,0)
            cases=scenarios(np.random.default_rng(37),mode,1,3,True,tight=True)
            self.assertEqual(len(cases),18)
            self.assertEqual(sum("-reverse" in t for t,*_ in cases),9)
            self.assertEqual(sum("-tight" in t for t,*_ in cases),12)
            for _,role,seed,_ in cases:
                self.assertEqual((seed+role)%len(ROLES),cue)

    def test_one_connection_control(self):
        original=torch.arange(BASE+EXTRAS,dtype=torch.float)
        copy=original.clone()
        index=BASE+OFFSETS["maneuver"]+33
        entry=ablate(copy,"maneuver",0,33)
        self.assertEqual(entry["previous"],index)
        self.assertEqual(torch.where(copy!=original)[0].tolist(),[index])
        self.assertEqual(copy[index],0)
        for args in (("maneuver",0,33),("fight",0,1),("maneuver",-1,1),("maneuver",1,64)):
            with self.assertRaises(ValueError):ablate(copy,*args)

    def test_draw_only_changes_release(self):
        allowed={OFFSETS[k]+8*w+i for k,(w,h) in EXTRA.items()
                 if k in ("response","maneuver","pursuit","exchange") for i in range(w)}
        changes=dimensions("draw",1)
        self.assertTrue(changes)
        for _,updates in changes:
            for role,index,_ in updates:
                self.assertEqual(role,1)
                self.assertIn(index,allowed)
        for final in (False,True):
            cases=scenarios(np.random.default_rng(43),"draw",1,3,final)
            self.assertEqual(len(cases),19 if final else 6)
            self.assertTrue(any("watch-armed" in t for t,_,_,_ in cases))
            self.assertTrue(any("watch" in t and "armed" not in t for t,_,_,_ in cases))
            self.assertTrue(all(n==(6 if "armed" in t else 3) for t,_,_,n in cases))

    def test_weave_changes_only_directional_history_to_look(self):
        for _,edits in dimensions("weave",1):
            for role,index,_ in edits:
                self.assertEqual(role,1)
                head,feature=divmod(index-OFFSETS["adaptation"],32)
                self.assertIn(head,(0,1))
                self.assertIn(feature,range(10) if not head else range(12,16))
        for final in (False,True):
            cases=scenarios(np.random.default_rng(271),"weave",1,2,final)
            self.assertEqual(len(cases),12 if final else 6)
            self.assertEqual(len({t for t,_,_,_ in cases}),len(cases))
            turns={name:n for name,_,_,n in cases if name.endswith("-evade")}
            self.assertEqual(turns,{"marks-"+prefix+"evade":8 if final else 4
                                    for prefix in ("","perch-","drift-")})

    def test_longbow_release(self):
        torch.manual_seed(27107)
        for practice in ("volley","steady","near","quick"):
            x,y=lessons.fight(65536,1,"cpu",bow=practice)
            draw=x[:,13]
            self.assertLessEqual(draw.max(),13/30+1e-6)
            primary=y[:,2+lessons.PRIMARY]>0
            release=y[:,2+lessons.RELEASE]>0
            self.assertFalse((primary & release).any())
            self.assertFalse((release & ((x[:,12]==0)|(x[:,14]>0))).any())
            self.assertGreater(int((release & (x[:,1]>1.08)).sum()),20)
            self.assertFalse((release & (x[:,1]>1.) & (draw<.32)).any())
            self.assertTrue((y[(x[:,1]>2.2),2+lessons.PRIMARY]==0).all())
            self.assertTrue((y[(x[:,1]>2.2),2+lessons.RELEASE]==0).all())
        x,y=lessons.track(8192,1,"cpu",bow="steady")
        self.assertGreater(int((x[:,5]>1.9).sum()),500)
        self.assertTrue(torch.isfinite(y).all())

    def test_patrol_duties(self):
        torch.manual_seed(82537)
        for practice in ("screen","flank","wall","column","sentry","rear","support","runner","rally","press",
                         "counter","rescue","sortie","cover","relief"):
            x,y=lessons.patrol(12288,1,"cpu",practice=practice)
            self.assertEqual(x.shape,(12288,56))
            self.assertEqual(y.shape,(12288,3))
            self.assertTrue(torch.all(x[:,:5].sum(1)==1))
            self.assertTrue((y[x[:,4]>0,0]>=.74).all())
            self.assertTrue((x[x[:,3]>0,6]==1).all())
            self.assertTrue((x[x[:,4]>0,7]==1).all())
            self.assertTrue((x[x[:,21]==0,20]==(1+x[x[:,21]==0,8])/2).all())
            self.assertTrue((y[x[:,13]>0,2]<0).all())
            self.assertTrue((y[(x[:,13]+x[:,7]+x[:,21])==0,2]>0).all())
            if practice in ("counter","rescue","sortie","cover","relief"):
                # A nearby steal remains worth attempting while our own
                # flag is missing, even though its carrier is unseen.
                reachable=(x[:,2]>0)&(x[:,5]>0)&(x[:,7]==0)&(x[:,17]>0)
                self.assertGreater(int(reachable.sum()),30)
                self.assertTrue((y[reachable,0]>2.).all())
            if practice in ("cover","relief"):
                cover=(x[:,3]>0)&(x[:,7]==0)
                near=cover&(x[:,17]>0)
                far=cover&(x[:,16]>1.)
                self.assertGreater(min(int(near.sum()),int(far.sum())),30)
                self.assertGreater(float(y[near,0].mean()-y[far,0].mean()),.7)
                self.assertLess(float(y[near,1].mean()),float(y[far,1].mean()))
            if practice in ("runner","rally","press"):
                clear=(x[:,2]>0)&(x[:,5]==0)
                short=clear&(x[:,16]<.12)
                far=clear&(x[:,16]>1.1)
                self.assertGreater(min(int(short.sum()),int(far.sum())),80)
                self.assertGreater(float(y[short,0].mean()-y[far,0].mean()),1.)
            self.assertTrue(((y>0).sum(0)>500).all() and ((y<0).sum(0)>500).all())

    def test_courier(self):
        def labels(style):
            torch.manual_seed(29235)
            return lessons.relay(12288,1,"cpu",long_trips=True,courier=style)
        x,y=labels("normal")
        for style,extra in (("run",10),("break",21)):
            a,b=labels(style)
            torch.testing.assert_close(a,x)
            change=torch.zeros_like(y)
            change[:,1]=extra*x[:,23]/12
            self.assertGreater(int((change>0).sum()),300)
            torch.testing.assert_close(b-y,change)

    def test_flag_recovery(self):
        torch.manual_seed(12535)
        for practice in ("split","guard","rush","raid","breakout","intercept"):
            x,y=lessons.recovery(32768,2,"cpu",practice=practice)
            self.assertTrue((y[(x[:,0]>0)&(x[:,6]>0),0]<0.).all())
            self.assertGreater(int(((x[:,7]>.8)&(x[:,8]>.8)).sum()),100)
            if practice=="breakout":
                tied=(x[:,0]>0)&(x[:,4]>0)&(x[:,5]==0)&(x[:,6]==0)
                self.assertTrue((y[tied,0]>1.6).all())
                self.assertGreater(int(tied.sum()),500)
        x,y=lessons.recovery(16384,2,"cpu")
        self.assertEqual(x.shape,(16384,40))
        self.assertEqual(y.shape,(16384,2))
        thief=x[:,2]>0
        attack=x[:,0]>0
        free=x[:,6]==0
        self.assertTrue((x[thief,5]==1).all())
        self.assertTrue((y[thief & free,0]>1.).all())
        self.assertTrue((y[attack & ~free,0]<0.).all())
        self.assertTrue((y[attack & free & (x[:,5]==0),0]>0).all())
        self.assertGreater(int((y[:,1]<0).sum()),2000)
        self.assertGreater(int((y[:,1]>0).sum()),2000)

    @classmethod
    def setUpClass(cls):
        torch.set_num_threads(1)

    def test_flag_trip_domains(self):
        torch.manual_seed(8121)
        a,b = lessons.relay(16384,1,"cpu")
        torch.manual_seed(8121)
        x,y = lessons.relay(16384,1,"cpu",long_trips=True)
        take = (x[:,18]>0) & (x[:,10]==0)
        self.assertGreater(int((take & (x[:,11]==2)).sum()),100)
        self.assertGreater(int((take & (x[:,11]<.5)).sum()),100)
        self.assertTrue((x[:,11]<=2.).all())
        torch.testing.assert_close(x[:,:11],a[:,:11])
        torch.testing.assert_close(x[:,12:],a[:,12:])
        torch.testing.assert_close(12*(y[:,0]-b[:,0])+1.4*(x[:,11]-a[:,11]),5.*take)
        torch.testing.assert_close(y[:,1:],b[:,1:])
        carried_use = x[:,31]>0
        self.assertTrue(carried_use.any() and (y[carried_use,3]<0).all())
        self.assertTrue((y[x[:,10]>0,2]<0).all())

    def test_floor_readout(self):
        torch.manual_seed(76470)
        x,y=lessons.footing(4096,1,"cpu")
        self.assertEqual(x.shape,(4096,40))
        self.assertEqual(y.shape,(4096,9))
        self.assertTrue(torch.isfinite(y).all())
        self.assertTrue(((y[:,0]>0)==((x[:,16]>0)&(x[:,3]==0))).all())
        self.assertTrue((x[:,5]<=x[:,4]).all() and (x[:,4]<=x[:,3]).all())
        self.assertTrue((y[x[:,5]>0,1].min()>y[x[:,4]==0,1].max()).item())
        torch.testing.assert_close(y[:,2:4]+x[:,32:34],1.45*x[:,:2])
        buttons=y[:,4:]+x[:,34:39]
        self.assertTrue((buttons[:,[1,2,4]]<0).all())
        self.assertTrue(((buttons[:,3]>0)==(x[:,27]>0)).all())
        self.assertTrue(((buttons[:,0]>0)==((x[:,24]>0)&(x[:,25]==0)&(x[:,26]==0))).all())

    def test_sweep_intervention_attribution(self):
        case = dict(scans=[4,0,0,1], requests=5, predicted_footprint_cost=1+4*(18/160)**2,
                    sweep_requests=[0,0,0,0], executed_sweeps=[0,0,0,0],
                    footprint_cost=0.,native_sweeps=0,dead=False)
        sweep_coverage("contacts-broad-passive", case)
        with self.assertRaises(RuntimeError):
            sweep_coverage("contacts-broad-passive", dict(case,footprint_cost=case["predicted_footprint_cost"]))
        wide = dict(case,sweep_requests=[0,0,0,5],executed_sweeps=[0,0,0,5],native_sweeps=5,footprint_cost=5.)
        sweep_coverage("contacts-broad-wide", wide)
        with self.assertRaises(RuntimeError):
            sweep_coverage("contacts-broad", wide)
        final = dict(wide,executed_sweeps=[0,0,0,4],native_sweeps=4,footprint_cost=4.)
        with self.assertRaises(RuntimeError):
            sweep_coverage("contacts-broad-wide", final)
        sweep_coverage("contacts-broad-wide", dict(final,dead=True))

    def test_continuous_search_audit(self):
        cone=[7.,65.,.9,.7,0.,-1.,-8.,25.,1.,0.]
        wide=[0.,160.,math.pi,math.pi,1.,0.,-60.,60.,0.,0.]
        cost=(65/160)**2
        bins=[0,1,0,0]
        empty=[0]*4
        case=dict(scans=bins, requests=1, predicted_footprint_cost=cost, presets=[1],
                  predicted_shapes=[cone], accepted_shapes=[cone], resized_sweeps=1,
                  sweep_requests=bins, executed_sweeps=bins, footprint_cost=cost,
                  native_sweeps=1, dead=False)
        sweep_coverage("contacts-broad", case)
        forced=[0,0,0,1]
        sweep_coverage("contacts-broad-wide", dict(case, accepted_shapes=[wide], resized_sweeps=0,
                       sweep_requests=forced, executed_sweeps=forced, footprint_cost=1.))
        sweep_coverage("contacts-broad-passive", dict(case, accepted_shapes=[], resized_sweeps=0,
                       sweep_requests=empty, executed_sweeps=empty, footprint_cost=0., native_sweeps=0))
        for change in (dict(resized_sweeps=0),dict(presets=[2]),dict(predicted_shapes=[]),
                       dict(accepted_shapes=[]),dict(footprint_cost=1.),dict(predicted_footprint_cost=1.)):
            with self.assertRaises(RuntimeError):
                sweep_coverage("contacts-broad",dict(case,**change))
        for column,value in enumerate([66.,-1.,.91,.71,1.,1.,26.,float("nan"),0.,2.]):
            bad=cone.copy()
            bad[column]=value
            with self.assertRaises(RuntimeError):
                sweep_coverage("contacts-broad",dict(case,accepted_shapes=[bad]))

    def test_case_order(self):
        cases=[("cross",2,165,2),("duel-reverse-spar",2,408,1)]
        opts=case_batch(cases,[{"role":2,"replace":[[0,1.]]}],3)
        self.assertEqual([(c["task"],c["seed"]) for c in opts["cases"]],
                         [("cross",165),("cross",166),("duel-reverse-spar",408)])
        self.assertEqual(opts["role"],2)
        groups=list(case_groups(cases+[("squad",2,101,6)],limit=4))
        self.assertEqual([case_batch(g,[],2)["count"] for g in groups],[4,4,1])
        self.assertEqual(groups[-1],[("squad",2,106,1,5)])
        self.assertEqual([r["index"] for g in groups for r in case_batch(g,[],2)["cases"]],
                         [0,1,0,0,1,2,3,4,5])
        self.assertEqual(opts["count"],3)
        bow=case_batch([("marks-perch-evade",1,777,4)],[],4)
        self.assertEqual([c["seed"] for c in bow["cases"]],list(range(777,781)))
        for extra in [("mixed",2,1,1),("marks-strafe",2,1,1),("cross",0,1,1),("duel",2,100,254),
                      ("contest-film",2,0,1),("squad",2,1<<30,1)]:
            with self.assertRaises(ValueError):
                case_batch(cases+[extra],[],3)

    def test_wire_order(self):
        model = make_model()
        params = list(ordered_parameters(model))
        n = 2 * len(EXTRA)
        self.assertEqual(sum(p.numel() for p in params[:-n]), BASE)
        i = 0
        for key, (width, height) in EXTRA.items():
            self.assertEqual(i, OFFSETS[key])
            self.assertIs(params[-n], model[key].weight)
            self.assertIs(params[-n+1], model[key].bias)
            self.assertEqual(tuple(params[-n].shape), (height,width))
            self.assertEqual(tuple(params[-n+1].shape), (height,))
            i += (width+1)*height
            n -= 2
        self.assertEqual(i, EXTRAS)
        self.assertEqual(response(24,None),OFFSETS["maneuver"]-1)
        self.assertEqual(response(2,15),OFFSETS["response"]+2*64+15)
        for out,feature in ((25,0),(-1,0),(1,-1),(1,64)):
            with self.assertRaises(ValueError):
                response(out,feature)

    def test_rune_grade_and_reach(self):
        torch.manual_seed(980132)
        x,y=skill_lessons.skill(32768,3,"cpu",practice="hillside")
        d=x[:,4]*12
        far=(x[:,1]>0)&(x[:,32]>0)&(d>15)&(x[:,9].abs()<.2)&(x[:,55]<-.12)
        self.assertGreater(far.sum(),60)
        self.assertTrue((y[far,3]<0).all())
        plant=y[:,3]>0
        self.assertGreater(plant.sum(),120)
        self.assertTrue((d[plant]<12.25).all())
        for sign in (-1,1):
            shots=plant & (x[:,55]*sign>.12) & (d>9) & (x[:,42].abs()<.2)
            self.assertGreater(shots.sum(),8)
            grade=x[shots,55]
            pitch=x[shots,42]+y[shots,12].tanh()/1.38
            self.assertTrue((pitch<grade-.13).all())

    def test_practiced_actions(self):
        torch.manual_seed(910271)
        for role in (3,6):
            x,y=skill_lessons.skill(65536,role,"cpu",practice="steady")
            self.assertEqual(x.shape,(65536,64))
            self.assertTrue(torch.isfinite(x).all() and torch.isfinite(y).all())
            if role==3:
                retry=(x[:,1]>0)&(x[:,37]>0)&(x[:,30]>0)&(x[:,40]>0)&(x[:,41]<.32)&(x[:,36]<1.3)
                self.assertGreater(retry.sum(),10)
                self.assertTrue((y[retry,9]>0).all() and (y[retry,2]<0).all())
                self.assertGreater((y[:,2]>0).sum(),10)
            else:
                strike=y[:,10]>0
                self.assertGreater(strike.sum(),10)
                self.assertTrue(((x[strike,25]>0)&(x[strike,52]>0)&(x[strike,16]>0)).all())
        cases=scenarios(np.random.default_rng(2097),"opener",6,1,True)
        self.assertEqual(sum(z[3] for z in cases),34)
        self.assertEqual({z[1] for z in cases},{6})
        for _,coords in dimensions("opener",6):
            self.assertTrue(all(r==6 and 0<=k<EXTRAS for r,k,_ in coords))

    def test_victory_floor(self):
        base = dict(experiment="duel",kind="duel",ticks=720,
                    start=[dict(team=t,health=100) for t in range(2)])
        win = dict(base,hp=[3,0],alive=[1,0],passed=True)
        lose = dict(base,hp=[0,100],alive=[0,1],passed=False)
        stall = dict(base,hp=[100,100],alive=[1,1],passed=False)
        rival = dict(win,experiment="duel-spar")
        panel = [[win,lose],[stall,stall],[lose,rival],[win,rival]]
        self.assertGreater(grade(win,"victory"),grade(stall,"victory"))
        self.assertGreater(grade(dict(lose,kind="contest",scores=[1,0]),"victory"),
                           grade(dict(win,kind="contest",scores=[0,1]),"victory"))
        self.assertEqual(select_finalist([1,4,3,2],panel,"victory"),3)
        self.assertEqual(select_finalist([1,4,3,0],panel,"victory"),0)
        self.assertEqual(select_finalist([1,4,3,2],panel,"margin"),1)

    def test_every_optimizer(self):
        initial = {r: np.zeros(EXTRAS, dtype=np.float32) for r in ROLES}
        rng = np.random.default_rng(782)
        for mode,roles in ([(m,[0]) for m in SQUAD_MODES]+
                           [(m,ROLES) for m in exchange.MODES]+
                           [(m,[1]) for m in ("precision","evasion","archery","loft","juke","stride","weave","draw")]+
                           [(m,ROLES) for m in ("duel","counter","skirmish","mastery","distance")]):
            for role in roles:
                with self.subTest(mode=mode,role=role):
                    basis = dimensions(mode,role)
                    if mode=="salvo":
                        for _,edits in basis:
                            for _,i,_ in edits:
                                if OFFSETS["utility"]<=i<OFFSETS["pursuit"]:
                                    self.assertIn((i-OFFSETS["utility"])%16,(1,9))
                                else:
                                    self.assertTrue(OFFSETS["formation"]<=i<OFFSETS["commitment"])
                    if mode=="escort":
                        self.assertTrue(all(OFFSETS["escort"]<=i<OFFSETS["escort"]+99
                                            for _,edits in basis for _,i,_ in edits))
                    self.assertEqual(len({k for k,v in basis}),len(basis))
                    self.assertEqual(propose(basis,np.zeros(len(basis)),initial),[])
                    for key, edits in basis:
                        self.assertGreater(len(edits),0)
                        for owner,index,weight in edits:
                            self.assertIn(owner,ROLES if mode in SQUAD_MODES else [role])
                            self.assertTrue(0<=index<EXTRAS and 0<abs(weight)<64,key)
                    patches = propose(basis, np.full(len(basis),10.),initial)
                    for patch in patches:
                        updates = dict(patch["replace"])
                        self.assertEqual(len(updates), len(patch["replace"]))
                        self.assertTrue(all(abs(w)<=60 for w in updates.values()))
                    for final in (False,True):
                        for task,owner,seed,count in scenarios(rng,mode,role,3,final):
                            if mode=="escort":
                                self.assertTrue(task.startswith("contest-flags"))
                            self.assertEqual(owner,role)
                            self.assertTrue(0<=seed<seed+count<1<<30)
                            if mode in exchange.MODES:
                                self.assertEqual(count,1)
                                column=exchange.MODES.index(mode)
                                self.assertEqual((seed+role)%len(ROLES),column)
                                self.assertTrue(all(((i-OFFSETS["exchange"])%192)//32==column
                                                    for _,edits in basis for r,i,w in edits))

    def test_composition(self):
        a = torch.zeros(BASE+EXTRAS)
        x,y = a.clone(),a.clone()
        y[BASE+10] = 1.
        self.assertEqual(merge(a,x,y),1)
        self.assertEqual(merge(a,x,y),1)
        z = a.clone()
        z[BASE+12] = -2.
        self.assertEqual(merge(a,x,z),1)
        expected = y+z
        for bad in (BASE+10,BASE+12,BASE-1,0):
            z = a.clone()
            z[bad] = 3.
            with self.assertRaises(ValueError):
                merge(a,x,z)
            self.assertTrue(torch.equal(x,expected))

    def test_radial_and_origin(self):
        x = torch.tensor([0.,0., -1.,2., 2.,-3., .001,.0002, 4.,5., 1.,0., 0.,-7., -9.,-2.],
                         requires_grad=True)
        y = radial(x)
        grad, = torch.autograd.grad(y.sum(),x)
        self.assertTrue(torch.isfinite(grad).all())
        torch.testing.assert_close(grad[:2],torch.ones(2))
        z = x.reshape(8,2)
        expected = z.norm(dim=-1).tanh()
        w = y.reshape(8,2)
        torch.testing.assert_close(w.norm(dim=-1),expected)
        torch.testing.assert_close(z[:,0]*w[:,1],z[:,1]*w[:,0])
        self.assertTrue(((z*w).sum(-1)[1:]>0).all())

    def test_disjoint_team_updates(self):
        touched = set()
        for mode in ("flank","formation","concentrate","commit"):
            changed = {(r,i) for _,entries in dimensions(mode,0) for r,i,_ in entries}
            self.assertFalse(touched.intersection(changed))
            touched.update(changed)
            self.assertTrue(all(i>=OFFSETS["formation"] for r,i in changed))

    def test_interventions(self):
        entries = list(schedule(SimpleNamespace(groups=["all"],count=9,opponent=True)))
        self.assertEqual(len(entries),len({e[0] for e in entries}))
        panel = {task:{"start_sha256":str((role,seq,n))} for task,role,seq,n in entries}
        comparisons(panel)
        for key,source in (("marks-evade-steady","marks-evade"),
                           ("contest-flags-wall-reverse-noescort","contest-flags-wall-reverse"),
                           ("squad-reverse-noformation","squad-reverse"),
                           ("triage-left-nosurvey","triage-left")):
            self.assertEqual(panel[key]["matched_start"],source)
        panel["marks-evade-steady"]["start_sha256"] = "different"
        with self.assertRaises(RuntimeError):
            comparisons(panel)

    def test_paired_worlds(self):
        a = dict(experiment="squad",role=0,seed=200,start=[{"ref":2**60+2,"x":.1}],
                 bank="test",world_digest="end")
        d = paired_digest([a])
        self.assertEqual(d,paired_digest([{**a,"bank":"other","world_digest":"new"}]))
        self.assertEqual(d,paired_digest([{**a,"start":[{"ref":2**32+2,"x":.1}]}]))
        for ref in (2**60+2,2**32+3,2**60,5):
            with self.assertRaises(RuntimeError):
                paired_digest([{**a,"start":a["start"]+[{"ref":ref,"x":.1}]}])
        for change in (dict(start=[{"ref":2**60+1,"x":.1}]),dict(seed=201),
                       dict(start=[{"ref":2**60+2,"x":.11}]),dict(pvp_stealth=True)):
            self.assertNotEqual(d,paired_digest([{**a,**change}]))
            with self.assertRaises(ValueError):
                validate_run(a,{**a,**change})
        with self.assertRaises(ValueError):
            validate_run(a,{**a,"world_digest":"different"})
        with self.assertRaises(RuntimeError):
            paired_digest([dict(seed=123)])

    def test_replay_coordinates(self):
        radius = 128.
        for a,b in ((0.,0.),(6.,-3.),(-4.,8.)):
            u,v = a/radius,b/radius
            for height in (0.,1.,3.):
                h = height/radius
                c = math.cosh(h)
                point = [c*math.cosh(u)*math.cosh(v),c*math.sinh(u),math.sinh(h),
                         c*math.cosh(u)*math.sinh(v)]
                self.assertEqual(ground(point,radius),[a,b])
        for yaw in (0.,1.27,-math.pi/2):
            self.assertAlmostEqual(ground([1.,0.,0.,0.],radius,yaw)[1],yaw,places=4)


if __name__ == "__main__":
    unittest.main()
