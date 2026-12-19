"""Offline scalar and training-path checks. No encoder weights or corpus needed."""

from decimal import Decimal, localcontext
import math
import unittest

import torch

from model import CandidateLoss, train_epoch


class LossTest(unittest.TestCase):
    def test_loss_and_derivative(self):
        # Independent high precision values for the actual input bits.
        for score, target in [(18., 1.), (-18., 0.), (80., 1.), (-80., 0.),
                              (-80., 1.), (80., 0.), (1e-8, .5), (-1e-8, .5),
                              (0., .5), (18., 1 - 1e-8), (-18., 1e-8),
                              (.75, .2), (2., .88079708), (-3., .05)]:
            with self.subTest(score=score, target=target), localcontext() as ctx:
                ctx.prec = 100
                x = torch.tensor(score, dtype=torch.float32, requires_grad=True)
                p = torch.tensor(target, dtype=torch.float64)
                loss = CandidateLoss.apply(x, p)
                loss.backward()
                a, b = Decimal(x.item()), Decimal(target)
                q = 1 / (1 + (-a).exp())
                expected = -(b * q.ln() + (1 - b) * (1 - q).ln())
                self.assertTrue(math.isclose(loss.item(), float(expected), rel_tol=2e-13))
                self.assertTrue(math.isclose(x.grad.item(), float(q - b), rel_tol=2e-6))

    def test_batch_reduction_and_gradient(self):
        x = torch.tensor([0., -.7, 1.25, 3.], dtype=torch.float64, requires_grad=True)
        p = torch.tensor([.5, 0., .8, 1.], dtype=torch.float64)
        self.assertTrue(torch.autograd.gradcheck(CandidateLoss.apply, (x, p)))
        (2 * CandidateLoss.apply(x, p)).backward()
        self.assertEqual(x.grad[0].item(), 0.)
        torch.testing.assert_close(x.grad, (x.detach().sigmoid() - p) * .5, rtol=1e-12, atol=0.)

    def test_trainer_preserves_teacher_precision(self):
        class Scores(torch.nn.Module):
            def __init__(self):
                super().__init__()
                self.values = torch.nn.Parameter(torch.tensor([18., 1e-8, -1e-8, 0.]))

            def forward(self, context, hypotheses, device):
                return self.values

        model = Scores()
        pairs = [("context", "candidate", p) for p in (1 - 2e-8, .5, .5, .5)]
        optimizer = torch.optim.SGD(model.parameters(), lr=0.)
        stats = train_epoch(model, optimizer, pairs, 4, torch.device("cpu"))
        self.assertEqual(stats["pairs"], 4)
        self.assertTrue(math.isfinite(stats["pair_loss"]))
        grad = model.values.grad
        self.assertGreater(grad[0].item(), 0.)  # Would reverse sign with a rounded target of 1.
        self.assertGreater(grad[1].item(), 0.)
        self.assertEqual(grad[1].item(), -grad[2].item())
        self.assertEqual(grad[3].item(), 0.)


if __name__ == "__main__":
    unittest.main()
