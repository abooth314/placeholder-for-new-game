"""Slow-gradient amplification for controlled Field optimizer comparisons."""
import torch


class Grokfast:
    """Use the game's first-gradient initialization for each independent module."""

    def __init__(self, params, decay=.98, gain=2.):
        if not 0 <= decay < 1 or not 0 <= gain < float("inf"):
            raise ValueError("Invalid Grokfast coefficients")
        self.params=tuple(params)
        self.decay=decay
        self.gain=gain
        self.average=None

    @torch.no_grad()
    def apply(self):
        grads=[p.grad for p in self.params]
        if not grads or any(g is None for g in grads):
            raise ValueError("Expected one dense gradient per trained parameter")
        if self.average is None:
            self.average=[g.clone() for g in grads]
        else:
            torch._foreach_mul_(self.average,self.decay)
            torch._foreach_add_(self.average,grads,alpha=1.-self.decay)
        torch._foreach_add_(grads,self.average,alpha=self.gain)
