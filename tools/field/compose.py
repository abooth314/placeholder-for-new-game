"""Combine disjoint outcome-training edits against one immutable Field roster."""
import argparse
import json
from pathlib import Path
import sys

import torch

from field_net import EXTRA, ROLES, export, make_model, ordered_parameters, read_into
from fit import references
from layout import OFFSETS, SHAPES, head_slice
from simulator import BASE, EXTRAS, sha


def unpack(folder, role):
    path = folder / f"role-{role}.field"
    model = make_model()
    seed = read_into(model, role, path)
    dims = list(ordered_parameters(model))
    offsets = torch.cat([v.detach().flatten() for v in dims])
    if offsets.numel() != BASE + EXTRAS or sum(v.numel() for v in dims[:-2*len(EXTRA)]) != BASE:
        raise ValueError("Unexpected residual layout")
    return model, seed, offsets, sha(path)


def merge(original, current, donor):
    """Only native search connections may differ. Reject conflicting proposals."""
    if not torch.equal(original[:BASE], donor[:BASE]):
        raise ValueError("Incompatible feature extractor or fitted head")
    touched = donor[BASE:] != original[BASE:]
    active = current[BASE:] != original[BASE:]
    conflict = (donor[BASE:] != current[BASE:]) & touched & active
    if torch.any(conflict):
        raise ValueError(f"Conflicting changes at residual index {int(torch.where(conflict)[0][0])}")
    current[BASE:][touched] = donor[BASE:][touched]
    return int(touched.sum())


def ablate(current, layer, output, feature):
    if layer not in EXTRA:
        raise ValueError("Only residual layers can be ablated")
    width, height = EXTRA[layer]
    if not (0 <= feature < width and 0 <= output < height):
        raise ValueError("Residual coordinate out of range")
    index = BASE + OFFSETS[layer] + output * width + feature
    value = float(current[index])
    if not value:
        raise ValueError("The proposed connection is already inactive")
    current[index] = 0.
    return {"layer": layer, "row": output, "column": feature, "previous": value}


def retain_row(original, current, layer, output):
    """Retain one base output and its bias during a diagnostic residual merge."""
    if layer not in EXTRA:
        raise ValueError("Expected a residual layer")
    width,height=EXTRA[layer]
    if not 0<=output<height:
        raise ValueError("Unknown residual row")
    start=BASE+OFFSETS[layer]
    row=slice(start+output*width,start+(output+1)*width)
    bias=start+width*height+output
    n=int((current[row]!=original[row]).sum())+int(current[bias]!=original[bias])
    current[row]=original[row]
    current[bias]=original[bias]
    return {"layer":layer,"output":output,"restored":n}


def silence_row(current, layer, output):
    """Remove an entire readout, including its bias, for a matched control."""
    if layer not in EXTRA:
        raise ValueError("Expected a residual layer")
    width,height=EXTRA[layer]
    if not 0<=output<height:
        raise ValueError("Unknown residual row")
    start=BASE+OFFSETS[layer]
    row=slice(start+output*width,start+(output+1)*width)
    bias=start+width*height+output
    count=int((current[row]!=0).sum())+int(current[bias]!=0)
    current[row]=0.
    current[bias]=0.
    return {"layer":layer,"output":output,"silenced":count}


def assemble(base, sources, role, ablations=(), heads=(), retain=(), silence=()):
    bank, seed, original, identity = unpack(base, role)
    current = original.clone()
    donors = []
    for folder, roles in sources:
        if role in roles:
            _, parent, values, digest = unpack(folder, role)
            if parent != seed:
                raise ValueError(f"Role {role} has a different seed in {folder}")
            count = merge(original, current, values)
            donors.append({"folder": str(folder), "sha256": digest, "changed": count})
    kept=[retain_row(original,current,name,int(row)) for r,name,row in retain if int(r)==role]
    muted = [ablate(current, name, int(row), int(col)) for r, name, row, col in ablations if int(r)==role]
    muted.extend(silence_row(current,name,int(row)) for name,row in silence)
    used=set()
    for folder,r,name in heads:
        if int(r)!=role:
            continue
        donor,parent,values,digest=unpack(Path(folder),role)
        if name in used or parent!=seed:
            raise ValueError("Repeated module or incompatible initialization seed")
        used.add(name)
        region=head_slice(name)
        count=int((current[region]!=values[region]).sum())
        current[region]=values[region]
        bank[name].load_state_dict(donor[name].state_dict())
        donors.append({"folder":str(folder),"sha256":digest,"head":name,"changed":count})
    with torch.no_grad():
        cursor = BASE
        for param in list(ordered_parameters(bank))[-2*len(EXTRA):]:
            param.copy_(current[cursor:cursor+param.numel()].view_as(param))
            cursor += param.numel()
        if cursor != current.numel():
            raise ValueError("Incomplete residual assignment")
    return bank, seed, current, {"base": identity, "edits": donors, "ablations": muted, "retained":kept,
                                 "changed": int((current != original).sum())}


def main():
    parser = argparse.ArgumentParser()
    for name in ("base", "models", "evidence"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--take", action="append", nargs=2, default=[], metavar=("ROSTER", "ROLES"),
                        help="Take changes from this roster for all or e.g. 1,2,6. Repeat for each source.")
    parser.add_argument("--ablate", action="append", nargs=4, default=[],
                        metavar=("ROLE", "LAYER", "OUTPUT", "INPUT"),
                        help="Mute a single residual connection in the new roster. Indices start at zero.")
    parser.add_argument("--take-head", action="append", nargs=3, default=[],
                        metavar=("ROSTER", "ROLE", "MODULE"),
                        help="Copy a fitted head with the same role and initialization seed.")
    parser.add_argument("--retain-row", action="append", nargs=3, default=[],
                        metavar=("ROLE","LAYER","OUTPUT"),
                        help="Restore the base residual row and bias after --take and before any --ablate.")
    parser.add_argument("--silence-row", action="append", nargs=2, default=[], metavar=("LAYER","OUTPUT"),
                        help="Clear that residual row and bias for every role after composition.")
    opt = parser.parse_args()
    if (not (opt.take or opt.ablate or opt.take_head or opt.silence_row) or any(int(a[0]) not in ROLES for a in opt.ablate)
            or any(int(r) not in ROLES or name not in SHAPES for _,r,name in opt.take_head)
            or any(int(r) not in ROLES or name not in EXTRA for r,name,_ in opt.retain_row)):
        parser.error("Specify a source or a valid ablation")
    torch.set_num_threads(2)
    sources = []
    for name, spec in opt.take:
        roles = ROLES if spec == "all" else tuple(int(r) for r in spec.split(","))
        if not set(roles).issubset(ROLES) or len(set(roles)) != len(roles):
            parser.error(f"Invalid roles {spec}")
        sources.append((Path(name), roles))
    if opt.models.exists() or opt.evidence.exists():
        raise FileExistsError("A fresh roster and evidence directory are required")
    roster = {r: assemble(opt.base, sources, r, opt.ablate, opt.take_head, opt.retain_row, opt.silence_row) for r in ROLES}
    opt.models.mkdir(parents=True)
    opt.evidence.mkdir(parents=True)
    manifest = {"command": sys.argv, "roles": {}}
    for role, (model, seed, values, report) in roster.items():
        path = opt.models / f"role-{role}.field"
        report["file"] = export(model, role, seed, path)
        restored, expected, reread, digest = unpack(opt.models, role)
        if seed != expected or not torch.equal(values, reread) or digest != report["file"]["sha256"]:
            raise ValueError("Composition failed round trip")
        torch.manual_seed(seed + 428003)
        references(restored, opt.evidence / f"reference-{role}.json")
        manifest["roles"][role] = report
        print(role, report["changed"], digest)
    (opt.evidence / "roster.json").write_text(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
