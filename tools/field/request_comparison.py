"""Paired audit of team requests in Coppermere. No inference or training here."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path

from battlegrounds import audit
from match_report import check_pairs


def route_identity(record):
    # Setup and solver elapsed seconds vary even for identical CPU tables.
    # Keep the device, graph, verification count and all unknown fields.
    timing = {"device_start","device_wait","reference","setup","solve"}
    return {k:v for k,v in record.items() if k not in timing}


def paired_results(root, protocol):
    design = json.loads(protocol.read_bytes())
    meta = json.loads((root/"manifest.json").read_bytes())
    cases = meta["cases"]
    lineups = design["seed"]
    if (check_pairs(cases) != "coppermere" or meta["executable_sha256"] != design["exe"]
            or len(cases) != 4*len(lineups) or {c["lineup"] for c in cases} != set(lineups)
            or cases[0]["seconds"] != design["seconds"] or len(lineups) != len(set(lineups))):
        raise ValueError("Unexpected executable, openings, duration or sides")
    groups = {}
    for i, label in enumerate(("normal", "silent")):
        expected = {key: value[i] for key, value in design["rosters"].items()}
        names = [key for key, roster in meta["rosters"].items() if roster["sha256"] == expected]
        if len(names) != 1 or names[0] in groups:
            raise ValueError("Wrong or duplicate control bank")
        groups[names[0]] = label
    worker = json.loads((root/"worker.json").read_bytes())
    if worker["exit_code"]:
        raise ValueError("Incomplete native worker")
    snapshots = {}
    queries = {}
    digest = hashlib.sha256()
    count = 0

    def stream():
        nonlocal count
        with (root/"matches.jsonl").open("rb") as f:
            for line in f:
                digest.update(line)
                count += 1
                yield line
                row = json.loads(line)
                i = row["case"]
                if not row["tick"]:
                    key = (row["lineup_seed"], row["side"])
                    # The upper word identifies a different World instance.
                    subjects = sorted((p["ref"] & 0xffffffff, p["team"], p["class"], p["position"],
                                       p["health"], p["learned"], p["ai"]) for p in row["pilots"])
                    opening = (subjects, row["sites"], row["fast"], route_identity(row["route_device"]))
                    if len(subjects) != 30 or snapshots.setdefault(key, opening) != opening:
                        raise ValueError("Opening changed between the two arms")
                if row.get("final"):
                    queries[i] = row["consult"]

    results = audit(stream(), cases, meta["rosters"])
    if (count != worker["rows"] or len(snapshots) != 2*len(lineups) or
            results != json.loads((root/"results.json").read_bytes())["results"]):
        raise ValueError("Worker, opening or result receipts changed")
    pairs = defaultdict(dict)
    for row in results:
        i = row["case"]
        arm = groups[cases[i]["models"]]
        q = queries[i]
        if not 0 <= q["delivered"] <= q["accepted"] <= q["asked"] <= q["available"]:
            raise ValueError("Impossible request counts")
        if (arm == "normal") != (q["asked"] > 0) or (arm == "silent" and (q["reports"] or q["advised"])):
            raise ValueError("The team information intervention was not applied")
        pairs[row["lineup"], row["side"]][arm] = dict(row, consult=q)
    return dict(protocol=hashlib.sha256(protocol.read_bytes()).hexdigest(), raw=digest.hexdigest(),
                pairs=[dict(seed=s, side=t, **pairs[s,t]) for s in lineups for t in ("blue", "red")])


def summarize(rows):
    if not rows:
        raise ValueError("No pairs")
    wins = Counter()
    margins = Counter()
    kills = Counter()
    consult = Counter()
    directions = Counter()
    by_lineup = Counter()
    for pair in rows:
        a,b = pair["normal"],pair["silent"]
        consult.update(a["consult"])
        if not a["complete"] or not b["complete"]:
            directions["unfinished"] += 1
            continue
        for arm in ("normal","silent"):
            row = pair[arm]
            wins[arm] += row["result"] == "W"
            margins[arm] += row["scores"][0] - row["scores"][1]
            kills[arm] += row["kills"][0]
        delta = int(a["result"]=="W") - int(b["result"]=="W")
        directions["normal" if delta>0 else "silent" if delta<0 else "same"] += 1
        by_lineup[pair["seed"]] += delta
    n = len(rows)-directions["unfinished"]
    # Do not count both colors of one opening as independent trials.
    better = sum(v>0 for v in by_lineup.values())
    worse = sum(v<0 for v in by_lineup.values())
    m = better+worse
    two_tail = min(1., 2.*sum(math.comb(m,i) for i in range(min(better,worse)+1))/2**m)
    return dict(paired=n, unfinished=directions["unfinished"], wins=dict(wins), margins=dict(margins),
                kills=dict(kills), normal_only=directions["normal"], silent_only=directions["silent"],
                openings_better=better, openings_worse=worse, sign_test=two_tail if n==len(rows) else None,
                consult=dict(consult))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--protocol", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--familiar", type=int, required=True, help="Number of repeated lineups at the start")
    opt = ap.parse_args()
    result = paired_results(opt.folder,opt.protocol)
    cut = 2*opt.familiar
    if not 0<cut<len(result["pairs"]):
        ap.error("Expected both repeated and new openings")
    result["familiar"] = summarize(result["pairs"][:cut])
    result["fresh"] = summarize(result["pairs"][cut:])
    with opt.output.open("x",encoding="utf-8") as f:
        json.dump(result,f,indent=2)
        f.write("\n")
    for key in ("familiar","fresh"):
        print(key,result[key])


if __name__=="__main__":
    main()
