"""Run from the isolated training environment with python -B tools/field/test_losses.py."""
import math

import torch
from torch.nn import functional as F

from losses import binary, categorical


def check(device):
    # Every row is an independent loss. Summing retains each input's gradient.
    x = torch.tensor([[9.,-9.,-9.],[-9.,-9.,9.],[0.,0.,0.],[6.,1.,6.],
                      [-50.,0.,-50.],[1000.,-1000.,0.],[2.,1.,0.],
                      [0.,-25.,-12.5]], device=device, requires_grad=True)
    labels = torch.tensor([0,2,0,2,1,1,2,0],device=device)
    loss = categorical(x,labels)
    g, = torch.autograd.grad(loss.sum(),x)
    typical = F.cross_entropy(x,labels,reduction="none")
    typical_g, = torch.autograd.grad(typical.sum(),x)
    for i, (row,k) in enumerate(zip(x.tolist(),labels.tolist())):
        j = row.index(max(row))
        terms = [math.exp(v-row[j]) if a!=j else 0. for a,v in enumerate(row)]
        s = math.fsum(terms)
        reference = math.log1p(s) + (row[j]-row[k])
        torch.testing.assert_close(loss[i].item(),reference,rtol=2e-6,atol=0.)
        prob = [(v if a!=j else 1.)/(1.+s) for a,v in enumerate(terms)]
        prob[k] = -math.fsum(v for a,v in enumerate(prob) if a!=k)
        torch.testing.assert_close(g[i],x.new_tensor(prob),rtol=2e-6,atol=0.)
    shifted = categorical(x+128.,labels)
    torch.testing.assert_close(shifted,loss,rtol=1e-6,atol=0.)
    z = torch.tensor([50.,-50.,18.,-18.,0.,0.,-1000.,1000.],device=device,requires_grad=True)
    y = torch.tensor([True,False,True,False,True,False,True,False],device=device)
    v = binary(z,y)
    dg, = torch.autograd.grad(v.sum(),z)
    ordinary = F.binary_cross_entropy_with_logits(z,y.float(),reduction="none")
    ordinary_g, = torch.autograd.grad(ordinary.sum(),z)
    ref = [math.log1p(math.exp(-50)),math.log1p(math.exp(-18)),math.log(2),1000.]
    slope = [math.exp(-50)/(1.+math.exp(-50)),math.exp(-18)/(1.+math.exp(-18)),.5,1.]
    torch.testing.assert_close(v, z.new_tensor(ref).repeat_interleave(2),rtol=2e-6,atol=0.)
    torch.testing.assert_close(dg,z.new_tensor([g for s in slope for g in (-s,s)]),rtol=2e-6,atol=0.)
    for fn,inputs in [(categorical,(x,labels.float())),(binary,(z,y.float()))]:
        try:
            fn(*inputs)
        except ValueError:
            continue
        raise AssertionError("A soft label silently entered a hard-label objective")
    print(device,"8 classes/choices, 8 buttons, shift and type checks passed")
    print("  FP32 winner dL/dz at margin 18",float(typical_g[0,0]),"->",float(g[0,0]))
    print("  FP32 pressed dL/dz at +50",float(ordinary_g[0]),"->",float(dg[0]))


if __name__=="__main__":
    check("cpu")
    if torch.cuda.is_available():
        check("cuda")
