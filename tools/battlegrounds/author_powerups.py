"""Rebuild matching, editable powerup art in Gulch and Coppermere's own packs.

The two modes share recipes through this authoring source, with no runtime
dependency between their content packs. Contact, cooldown and buffs remain
owned by each native match. No client mesh, raster image or sound is an input.
"""
from __future__ import annotations
import copy
import hashlib
import json
import math
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]


class Recipe:
    def __init__(self, ink):
        self.data={'material':'stone','parts':[],'lights':[{'center':[0,1.1,0],'color':ink,'radius':3.6,'intensity':.22}]}

    def part(self, kind, p, size, ink, finish='plain', **kw):
        d=dict(primitive=kind,center=list(p),size=list(size),color=list(ink),finish=finish)
        d.update(kw);self.data['parts'].append(d)

    def box(self,p,size,ink,finish='plain'):self.part('box',p,size,ink,finish)
    def orb(self,p,size,ink):self.part('ellipsoid',p,size,ink,sides=10,latitude_bands=6)
    def beam(self,a,b,r,ink):self.part('beam',a,[r,.02,.02],ink,end=list(b),sides=7)
    def ring(self, radius, y, ink, thickness=.035):
        for i in range(24):
            a=i*math.tau/24;b=(i+1)*math.tau/24
            self.beam([radius*math.cos(a),y,radius*math.sin(a)],
                      [radius*math.cos(b),y,radius*math.sin(b)],thickness,ink)


def base(ink):
    r=Recipe(ink)
    r.ring(.60,.38,ink)
    r.ring(.43,.44,[.88,.83,.57],.022)
    r.part('beacon',[0,.31,0],[.54,.34,.31],ink,opacity=.16,sides=12)
    for i in range(6):
        a=i*math.tau/6
        r.orb([.50*math.cos(a),.51+(i%3)*.19,.50*math.sin(a)],[.035,.055,.035],ink)
    return r


def speed():
    r=base([.93,.72,.20]);leather=[.42,.25,.10];gold=[.90,.67,.23];ivory=[.89,.89,.74]
    for side in [-1,1]:
        x=side*.24
        r.box([x,.98,0],[.29,.66,.32],leather,'boards')
        r.orb([x,.68,.18],[.20,.16,.38],leather)
        r.box([x,.58,.16],[.39,.09,.68],[.20,.15,.09])
        r.box([x,1.31,0],[.36,.12,.37],gold)
        r.box([x,.94,.18],[.29,.075,.06],gold)
        r.box([x,.94,.22],[.10,.15,.035],[.77,.77,.62])
        for i in range(3):
            a=[x+side*.12,1.04+i*.10,-.05]
            b=[x+side*(.48+i*.11),1.37+i*.12,-.03]
            r.beam(a,b,.045,ivory)
            r.part('leaf',a,[.10,.055,.025],ivory,'weave',end=b)
    return r.data


def renewal():
    r=base([.20,.89,.40]);green=[.20,.75,.35];light=[.79,.96,.67]
    r.orb([0,1.05,0],[.39,.48,.19],green)
    for z in [-.23,.23]:
        r.box([0,1.09,z],[.13,.63,.055],light)
        r.box([0,1.09,z],[.48,.13,.055],light)
    for side in [-1,1]:
        r.part('leaf',[side*.1,.70,0],[.15,.12,.025],[.35,.82,.31],'foliage',end=[side*.58,1.30,0])
        r.beam([0,.68,0],[side*.39,1.17,0],.028,[.67,.91,.38])
    r.orb([0,1.56,0],[.07,.10,.07],light)
    return r.data


def fury():
    r=base([.97,.24,.12]);red=[.65,.16,.08];gold=[.93,.55,.18];iron=[.24,.23,.20]
    r.box([0,.76,0],[.44,.32,.37],iron)
    r.box([0,.91,0],[.53,.12,.43],gold)
    r.box([0,1.16,.02],[.55,.45,.33],red)
    for i in range(4):
        x=-.21+i*.14
        r.orb([x,1.42,.09],[.083,.13,.17],red)
        r.box([x,1.38,.24],[.095,.10,.045],gold)
    r.orb([.32,1.13,.18],[.14,.22,.15],red)
    for x in [-.17,.17]:
        r.orb([x,.77,.21],[.045,.045,.03],gold)
    return r.data


def replace_records(path, replacements):
    # Replace only the selected JSON value spans. Other agents' authored
    # records, formatting and fields are preserved byte-for-byte.
    original=path.read_text(encoding='utf-8');decoder=json.JSONDecoder()
    start=original.index('[',original.index('"visuals"'))+1;at=start;edits=[];seen=set()
    while True:
        while original[at].isspace() or original[at]==',':at+=1
        if original[at]==']':break
        row,end=decoder.raw_decode(original,at)
        if row['id'] in replacements:
            new={'id':row['id'],**copy.deepcopy(replacements[row['id']])}
            text=json.dumps(new,indent=2)
            indent=original[original.rfind('\n',0,at)+1:at]
            text=text.replace('\n','\n'+indent)
            if row!=new:edits.append((at,end,text))
            seen.add(row['id'])
        at=end
    assert seen==set(replacements),(path,seen)
    result=original
    for begin,end,text in reversed(edits):result=result[:begin]+text+result[end:]
    assert json.loads(result)
    assert path.read_text(encoding='utf-8')==original,'Content changed during authoring; rerun without overwriting it'
    if result!=original:path.write_text(result,encoding='utf-8')
    return len(edits)


def main():
    recipes={'speed':speed(),'renewal':renewal(),'fury':fury()}
    gulch={'gulch:speed':recipes['speed'],'gulch:restoration':recipes['renewal'],'gulch:fury':recipes['fury']}
    basin={'coppermere:swiftness':recipes['speed'],'coppermere:renewal':recipes['renewal'],'coppermere:fury':recipes['fury']}
    count=replace_records(ROOT/'assets/gulch/scenery.json',gulch)
    count+=replace_records(ROOT/'src/modes/coppermere/content/landmarks.json',basin)
    digest=hashlib.sha256(json.dumps(recipes,sort_keys=True).encode()).hexdigest()
    print(f'Authored 3 shared powerup recipes, {count} changed mode records, recipe SHA-256 {digest}')


if __name__=='__main__':main()
