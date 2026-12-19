"""Select entire class banks and retain their original parity inputs."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
from bundle import describe, read
from layout import ROLES


def choose(base, sources):
    selected = {role:base for role in ROLES}
    changed = set()
    for role, folder in sources:
        if role not in selected or role in changed:
            raise ValueError("Unknown or repeated class")
        selected[role] = folder
        changed.add(role)
    return selected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source","history","models","evidence"):
        parser.add_argument("--"+key,type=Path,required=True)
    parser.add_argument("--take",nargs=3,action="append",required=True,metavar=("ROLE","MODELS","HISTORY"))
    args=parser.parse_args()
    selected=choose((args.source,args.history),[(int(r),(Path(m),Path(h))) for r,m,h in args.take])
    cache={folder:read(folder) for folder,_ in selected.values()}
    manifests={folder:describe(data) for folder,data in cache.items()}
    models,proofs,parents={},{},{}
    for role,(folder,history) in selected.items():
        bank=f"role-{role}.field"
        reference=f"reference-{role}.json"
        models[bank]=cache[folder][bank]
        proofs[reference]=(history/reference).read_bytes()
        if not isinstance(json.loads(proofs[reference]),dict):
            raise ValueError("Malformed training reference")
        parents[role]=dict(folder=str(folder.resolve()),history=str(history.resolve()),
                           roster=manifests[folder]["roster"],
                           reference_sha256=hashlib.sha256(proofs[reference]).hexdigest())
    expected=describe(models)
    if args.models.exists() or args.evidence.exists() or args.models.resolve()==args.evidence.resolve():
        raise FileExistsError("Fresh, separate model and evidence directories are required")
    for dest,content in ((args.models,models),(args.evidence,proofs)):
        dest.mkdir(parents=True)
        for name,data in content.items():
            path=dest/name
            with path.open("xb") as f:
                f.write(data)
            if path.read_bytes()!=data:
                raise IOError("Roster selection failed round trip")
    if describe(read(args.models))!=expected:
        raise ValueError("Selected banks differ")
    report=dict(command=sys.argv,parents=parents,selected=expected)
    (args.evidence/"selection.json").write_text(json.dumps(report,indent=2)+"\n")
    print("Selected",expected["roster"],"Run the native verify command before evaluation.")


if __name__=="__main__":
    main()
