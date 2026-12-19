"""Training graph for the opt-in native Field policy. No Python inference in game."""
import hashlib
import math
from pathlib import Path
import struct

import numpy as np
import torch
from torch import nn
from torch.nn import functional as F

from layout import EXTRA, MAGIC, ROLES, SHAPES, VERSION, digest

NAMES = ("Swordsman", "Archer", "Cleric", "Arcanist", "", "Oathkeeper", "Infiltrator")


class Head(nn.Module):
    def __init__(self, sizes):
        super().__init__()
        i, a, b, o = sizes
        self.l1, self.l2, self.out = nn.Linear(i, a), nn.Linear(a, b), nn.Linear(b, o)

    def forward(self, x):
        y = self.out(F.silu(self.l2(F.silu(self.l1(x)))))
        if not self.training and self.out.out_features in (23,25):
            return torch.cat((y[...,:-21], y[...,-21:].clamp(-16.,16.)), -1)
        return y


def radial(x):
    pairs = x.view(*x.shape[:-1], 8, 2)
    radius = (pairs.square().sum(-1, keepdim=True) + 1.e-12).sqrt()
    return (pairs * (radius.tanh() / radius)).flatten(-2)


class History(nn.Module):
    """Three complex recurrent layers with trainable leaky update periods."""
    def __init__(self):
        super().__init__()
        self.layers = nn.ModuleList([nn.Linear(8, 16), nn.Linear(16, 16), nn.Linear(16, 16)])
        self.cells = nn.ModuleList([nn.Linear(32, 40) for _ in range(3)])
        self.fuse = nn.Linear(48, 16)
        self.out = nn.Linear(16, 3)
        self.theta = nn.Parameter(torch.tensor([math.log(2 / 28), math.log(14 / 16)]))
        with torch.no_grad():
            for c in self.cells:
                c.bias[8:16].fill_(1.5)

    def step(self, x, state):
        period = 2 + 30 * self.theta.sigmoid()
        phase = torch.remainder(state[-1] + period.reciprocal(), 1)
        mix = 0.1 + 0.9 * (0.5 + 0.5 * torch.cos(phase * (2 * math.pi))).square()
        new = []
        for i, (layer, cell) in enumerate(zip(self.layers, self.cells)):
            h, c = state[2*i:2*i+2]
            gates = cell(torch.cat([F.silu(layer(x)), h], -1))
            write, keep, expose = gates[..., :24].sigmoid().repeat_interleave(2, -1).chunk(3, -1)
            next_c = keep * c + write * radial(gates[..., 24:])
            next_h = expose * radial(next_c)
            if i:
                g = mix[..., i-1:i]
                next_h = h + g * (next_h - h)
                next_c = c + g * (next_c - c)
            new.extend((next_h, next_c))
            x = next_h
        features = F.silu(self.fuse(torch.cat(new[::2], -1)))
        return self.out(features).tanh(), (*new, phase)

    def forward(self, xs):
        state = (xs.new_zeros(xs.size(1), 16),) * 6 + (xs.new_zeros(xs.size(1), 2),)
        result = []
        for x in xs.unbind(0):
            y, state = self.step(x, state)
            result.append(y)
        return torch.stack(result)


def make_model():
    model = nn.ModuleDict({**{k: Head(dims) for k, dims in SHAPES.items()}, "history": History()})
    for name, shape in EXTRA.items():
        model[name] = nn.Linear(*shape)
        nn.init.zeros_(model[name].weight)
        nn.init.zeros_(model[name].bias)
    return model


EXTRA_HEADS = {"attention":"aperture", "retention":"evict", "bearing":"orientation", "support":"rendezvous"}


def module(model, name, *, initialize=False):
    if name not in EXTRA_HEADS:
        return model[name]
    # Views of the same parameters, not copies. Only an explicitly
    # requested fit may initialize a disconnected zero extension.
    net = nn.Sequential(model[name+"_in"], nn.SiLU(), model[name+"_hidden"],
                        nn.SiLU(), model[EXTRA_HEADS[name]])
    if initialize and not any(bool(v.detach().count_nonzero()) for v in net.parameters()):
        for layer in (net[0],net[2],net[4]):
            layer.reset_parameters()
    return net


def ordered_parameters(model):
    for name in SHAPES:
        yield from model[name].parameters()
    h = model["history"]
    for layer in (h.layers, h.cells, h.fuse, h.out):
        yield from layer.parameters()
    yield h.theta
    for name in EXTRA:
        yield from model[name].parameters()


def export(model, role, seed, file):
    values = torch.cat([v.detach().flatten() for v in ordered_parameters(model)]).cpu().numpy().astype("<f4")
    if role not in ROLES or not np.isfinite(values).all() or abs(values).max() > 64:
        raise ValueError("Invalid Field coefficients")
    data = values.tobytes()
    raw = struct.pack("<8sIIIIQ", MAGIC, VERSION, role, seed, len(values), digest(data)) + data
    with Path(file).open("xb") as out:
        out.write(raw)
    return {"sha256": hashlib.sha256(raw).hexdigest(), "floats": len(values),
            "max_abs": float(abs(values).max()), "bytes": len(raw)}


def read_into(model, role, file, *, extend_v4=False, extend_v5=False, extend_v6=False, extend_v7=False,
              extend_v8=False, extend_v9=False, extend_v10=False, extend_v11=False, extend_v12=False,
              extend_v13=False,extend_v14=False,extend_v15=False,extend_v16=False,extend_v17=False,extend_v18=False,
              extend_v19=False,extend_v20=False,extend_v21=False,extend_v22=False,extend_v23=False,extend_v24=False,
              extend_v25=False):
    raw = Path(file).read_bytes()
    magic, version, index, seed, size, h = struct.unpack("<8sIIIIQ", raw[:32])
    options = [i for i,flag in enumerate((extend_v4,extend_v5,extend_v6,extend_v7,extend_v8,extend_v9,
                                         extend_v10,extend_v11,extend_v12,extend_v13,extend_v14,extend_v15,extend_v16,extend_v17,
                                         extend_v18,extend_v19,extend_v20,extend_v21,extend_v22,extend_v23,extend_v24,
                                         extend_v25),4) if flag]
    if len(options)>1:
        raise ValueError("Multiple conversion sources")
    schema = options[0] if options else VERSION
    if (magic, version, index) != (MAGIC, schema, role) or h != digest(raw[32:]) or 4 * size + 32 != len(raw):
        raise ValueError("Invalid Field checkpoint")
    expected = {4:48286, 5:49944, 6:57842, 7:59111, 8:61006, 9:62731, 10:63556,
                11:63590,12:64611,13:69436,14:69568,15:69667,16:69931,17:70191,18:70404,19:70796,
                20:71165,21:71247,22:71418,23:71484,24:71614,25:79105}.get(
                    schema,sum(v.numel() for v in ordered_parameters(model)))
    if size != expected:
        raise ValueError("Wrong number of parameters")
    x = torch.from_numpy(np.frombuffer(raw[32:], dtype="<f4").copy())
    if extend_v4:
        x = F.pad(x,(0,1658))
    if schema<8:
        x = F.pad(x,(0,1895))
    if schema<9:
        x = F.pad(x,(0,1725))
    if schema<10:
        x = F.pad(x,(0,825))
    if schema<11:
        x = F.pad(x,(0,34))
    if schema<12:
        x = F.pad(x,(0,1021))
    if schema<13:
        x = F.pad(x,(0,4825))
    if schema<14:
        x = F.pad(x,(0,132))
    if schema<15:
        x = F.pad(x,(0,99))
    if schema<16:
        x = F.pad(x,(0,264))
    if schema<17:
        x = F.pad(x,(0,260))
    if schema<18:
        x = F.pad(x,(0,213))
    if schema<19:
        x = F.pad(x,(0,392))
    if schema<20:
        x = F.pad(x,(0,369))
    if schema<21:
        x = F.pad(x,(0,82))
    if schema<22:
        x = F.pad(x,(0,171))
    if schema<23:
        x = F.pad(x,(0,66))
    if schema<24:
        x = F.pad(x,(0,130))
    if schema<25:
        x = F.pad(x,(0,7491))
    if schema<26:
        x = F.pad(x,(0,8830))
    if not torch.isfinite(x).all() or x.abs().max() > 64:
        raise ValueError("Non-finite or unbounded Field checkpoint")
    with torch.no_grad():
        # Retain the original reader layout and the original learned readouts.
        # New inputs are disconnected. The new scorer starts at exact zero.
        skill = model["skill"]
        expanded = {id(model["plan"].l1.weight):20,id(model["travel"].l1.weight):26} if schema<6 else {}
        new_head = {id(v) for v in skill.parameters()} if schema < 6 else set()
        if schema == 6:
            expanded[id(skill.l1.weight)] = 48
        if schema < 7:
            skill.out.weight.zero_()
            skill.out.bias.zero_()
        for v in ordered_parameters(model):
            if id(v) in new_head:
                continue
            if schema==6 and (v is skill.out.weight or v is skill.out.bias):
                count=10*(v.numel()//v.size(0))
                saved=x[:count].reshape(10,*v.shape[1:])
                v[:8].copy_(saved[:8])
                v[11:13].copy_(saved[8:])
                x=x[count:]
                continue
            if id(v) in expanded:
                width=expanded[id(v)]
                count=v.size(0)*width
                v.zero_()
                v[:,:width].copy_(x[:count].reshape(v.size(0),width))
                x=x[count:]
                continue
            v.copy_(x[:v.numel()].view_as(v))
            x = x[v.numel():]
    if x.numel():
        raise ValueError("Unexpected trailing weights")
    return seed
