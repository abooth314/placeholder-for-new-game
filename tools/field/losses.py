"""Hard-label Field losses. Keep the small tail even when 1+tail rounds to 1.

Soft teachers require a different residual. The native implementation in
ai/teacher_loss.hpp takes teacher and student logits, never rounded labels.
"""
import torch
from torch.nn import functional as F


def categorical(logits, labels):
    if logits.ndim != 2 or labels.shape != logits.shape[:-1] or labels.dtype != torch.long:
        raise ValueError("Expected one integer class per example")
    peak, winner = logits.max(dim=-1, keepdim=True)
    gap = logits - peak
    # Never form log(1 + tail), or backpropagate through two unit terms
    # which cancel at the winner and can swallow the derivative of log1p.
    tail = gap.exp().scatter(-1, winner, 0.).sum(-1)
    penalty = -gap.gather(-1, labels[:, None]).squeeze(-1)
    correction = torch.where(labels == winner.squeeze(-1), 0., penalty)
    return correction + torch.log1p(tail)


def binary(logits, labels):
    if labels.shape != logits.shape or labels.dtype != torch.bool:
        raise ValueError("Expected one boolean per button")
    # softplus(-z) and softplus(z) give opposite, symmetric tails.
    return F.softplus(torch.where(labels, -logits, logits))
