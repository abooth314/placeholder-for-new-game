"""Physical label sign, partition, identity and robust-fit tests."""
import math
import unittest

import numpy as np

from release_data import validate
from release_fit import example, regress


class ReleaseTests(unittest.TestCase):
    def test_one_tick_tanh_inverse(self):
        src = dict(yaw=.24,pitch=-.1,turn_rate=4.5)
        shot = dict(range=16.,samples=7,span=17.,visible=True,shield=False,closest=.5,
                    miss_side=.24,miss_up=-.32)
        dy,dp = example(src,shot)
        self.assertLess(dy,0)
        self.assertGreater(dp,0)
        high = example(src,shot,1.25)
        self.assertEqual(high[0],dy)
        self.assertGreater(high[1],dp)
        for value,key,err in ((dy,"yaw",.24),(dp,"pitch",-.32)):
            rotated = (math.tanh(src[key]+value)-math.tanh(src[key]))*4.5/30
            self.assertAlmostEqual(16*math.tan(rotated),-err)
        for patch in [dict(visible=False),dict(shield=True),dict(samples=0),dict(span=2.)]:
            self.assertIsNone(example(src,{**shot,**patch}))

    def test_reject_other_split_and_ambiguous_launch(self):
        bank = dict(digest="23",seed=17)
        cmd = dict(tick=45,focus=23,target=23,inputs=[0.]*64)
        shot = dict(tick=45,focus=23,hit=True)
        row = dict(experiment="marks-post-calibrate",task="marks",role=1,seed=31,bank="23",
                   updates=0,missed=0,teacher=False,continuity=True,initialization_seed=17,
                   information=dict(unbound=0),score=dict(hits=1,resolved=1),
                   arrow_trace=[shot],corrections=[cmd])
        def check(**overrides):
            r = {**row,**overrides}
            return validate(r,row["experiment"],r["seed"],1,bank)
        self.assertEqual(check(),(1,1))
        self.assertEqual(check(corrections=[]),(1,0))
        for patch in (dict(seed=1<<30),dict(seed=2<<30),dict(bank="24"),
                      dict(corrections=[cmd,cmd]),dict(corrections=[{**cmd,"target":12}]),
                      dict(continuity=False),dict(information=dict(unbound=1))):
            with self.assertRaises(ValueError):
                check(**patch)

    def test_robust_fit_excludes_control_and_limits_outlier(self):
        x = np.array([[1.,1.],[-1.,1.]]*30)
        y = x@np.array([[.2,-.1],[.05,.3]])
        w = np.ones(len(x))
        w[-1] = 0
        good = regress(x,y,w,.001,.04)
        y[-1,:] = -300.
        np.testing.assert_equal(regress(x,y,w,.001,.04),good)
        y[2,0] = 15.
        fit = regress(x,y,w,.001,.04)
        np.testing.assert_allclose(fit,good,atol=.002)
        np.testing.assert_array_equal(fit[1],good[1])
        with self.assertRaises(ValueError):
            regress(x,y,w,0,.1)
