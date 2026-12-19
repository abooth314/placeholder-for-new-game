"""Measure long stationary spells away from objectives in detailed Coppermere runs.

These are review candidates, not proof of a movement error. A pilot can be
standing watch, engaging at range, deliberately waiting or immobilized.
"""
import argparse
import collections
import hashlib
import json
import math
from pathlib import Path


def separation(u, v):
    # Coppermere's H3 map uses unit hyperboloid coordinates and L=256 m.
    # This is chord-to-geodesic distance, not a terrain path length.
    dot = u[0]*v[0]-sum(a*b for a,b in zip(u[1:],v[1:]))
    return 256*math.acosh(max(1.,dot))


def position(u):
    return [round(256*x,2) for x in (math.asinh(-u[1]),math.atanh(u[3]/u[0]),math.asinh(u[2]))]


class Movement:
    def __init__(self, row):
        self.sites = row["sites"]
        self.side = int(row["side"]=="red")
        self.lineup = row["lineup_seed"]
        self.model = row["roster"]
        self.prior = {}
        self.pending = {}
        self.tick = 0
        self.spells = []
        self.totals = [collections.Counter() for _ in range(2)]

    def finish(self, token):
        run=self.pending.pop(token,None)
        if run and run["duration"]>=30:
            self.spells.append(run)
            total=self.totals[run["side"]]
            total["stationary_seconds"]+=run["duration"]
            total["attempts"]+=run["input"]
            total["failures"]+=run["failure"]
            total["episodes"]+=1
            total["longest"]=max(total["longest"],run["duration"])

    def add(self,row):
        elapsed=(row["tick"]-self.tick)/30
        if not 0<elapsed<=5:
            raise ValueError("Expected five-second or final snapshots")
        current={u["ref"]:u for u in row["pilots"]}
        if len(current)!=len(row["pilots"]):
            raise ValueError("Duplicate pilot identity")
        for token in self.prior.keys()-current.keys():
            self.finish(token)
        for token,body in current.items():
            index=int(body["team"]!=self.side)
            prior=self.prior.get(token)
            if not prior or self.tick<30*30 or not prior["ai"] or not body["ai"]:
                self.finish(token)
                continue
            travel=body["distance"]-prior["distance"]
            if travel<0:
                raise ValueError("Travel counter went backwards")
            total=self.totals[index]
            total["pilot_seconds"]+=elapsed
            total["travel"]+=travel
            if travel>elapsed*.05 or any(separation(site,body["position"])<12 for site in self.sites):
                self.finish(token)
                continue
            if token not in self.pending:
                self.pending[token]=dict(side=index,role=body["class"],ref=token,location=position(body["position"]),
                                         start=self.tick/30,duration=0.,wet=0,wade=0,ride=0,input=0,failure=0,route=0)
            run=self.pending[token]
            run["duration"]+=elapsed
            run["wet"]+=int(body["swimming"])
            run["wade"]+=int(body["water"]==1)
            run["ride"]+=int(body["mounted"])
            run["input"]+=int(math.hypot(*body["walk"])>.3)
            run["failure"]+=int(body["path_failed"])
            run["route"]+=int(bool(body["accepted"]&(1<<13)))
        self.prior=current
        self.tick=row["tick"]

    def report(self):
        for token in list(self.pending):
            self.finish(token)
        self.spells.sort(key=lambda s:-s["duration"])
        return dict(roster=self.model,lineup=self.lineup,team=self.side,tick=self.tick,
                    totals=self.totals,spells=self.spells)


def analyze(folder):
    metadata=json.loads((folder/"manifest.json").read_bytes())
    summary=json.loads((folder/"results.json").read_bytes())
    scenes={}
    digest=hashlib.sha256()
    with (folder/"matches.jsonl").open("rb") as f:
        for line in f:
            digest.update(line)
            x=json.loads(line)
            i=x["case"]
            if not x["tick"]:
                if i in scenes or not metadata["cases"][i]["detail"]:
                    raise ValueError("Expected one detailed opening per case")
                scenes[i]=Movement(x)
            else:
                scenes[i].add(x)
    if digest.hexdigest()!=summary["receipts_sha256"] or len(scenes)!=len(summary["results"]):
        raise ValueError("Incomplete or changed match receipts")
    return [scenes[i].report() for i in range(len(scenes))]


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence",type=Path)
    args=parser.parse_args()
    reports=analyze(args.evidence)
    with (args.evidence/"movement.json").open("x",encoding="utf-8") as out:
        json.dump(reports,out,indent=2)
    for i,report in enumerate(reports):
        print(i,report["lineup"],report["team"],"Field and scripted stationary seconds",
              *[t["stationary_seconds"] for t in report["totals"]])
