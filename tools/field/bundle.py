"""Write a new frozen runtime roster from validated, complete native banks."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
from layout import BASE, EXTRAS, MAGIC, ROLES, VERSION, digest


def describe(files):
    info = dict(format=VERSION, parameters_per_role=BASE+EXTRAS, banks=[], sha256={})
    identity=struct.pack("<Q",VERSION)
    for role in ROLES:
        name=f"role-{role}.field"
        raw=files[name]
        magic,version,index,seed,size,tag=struct.unpack("<8sIIIIQ",raw[:32])
        if ((magic,version,index,size)!=(MAGIC,VERSION,role,BASE+EXTRAS) or
                len(raw)!=32+size*4 or digest(raw[32:])!=tag or
                not all(math.isfinite(x) and abs(x)<=64 for x, in struct.iter_unpack("<f",raw[32:]))):
            raise ValueError(f"Invalid bank {name}")
        info["banks"].append(dict(role=role,seed=seed,digest=str(tag)))
        info["sha256"][name]=hashlib.sha256(raw).hexdigest()
        identity+=struct.pack("<QQ",role,tag)
    info["roster"]=str(digest(identity))
    return info


def read(folder):
    return {name:(folder/name).read_bytes() for name in (f"role-{r}.field" for r in ROLES)}


def verify(folder):
    roster=json.loads((folder/"roster.json").read_text(encoding="utf-8"))
    if roster!=describe(read(folder)):
        raise ValueError("Roster identity does not agree with the runtime banks")
    return roster


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source",type=Path,required=True)
    ap.add_argument("--output",type=Path,help="New directory. Without this argument, verify a packaged roster.")
    opt=ap.parse_args()
    if opt.output:
        payload=read(opt.source)
        info=describe(payload)
        opt.output.mkdir(parents=True,exist_ok=False)
        for name,raw in payload.items():
            with (opt.output/name).open("xb") as dest:
                dest.write(raw)
        with (opt.output/"roster.json").open("x",encoding="utf-8",newline="\n") as manifest:
            manifest.write(json.dumps(info,indent=2)+"\n")
    print("Field roster",verify(opt.output or opt.source)["roster"])


if __name__=="__main__":
    main()
