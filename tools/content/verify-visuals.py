"""Cheap recipe and transferred-art checks; native qualification is separate."""
from pathlib import Path
import ast
import collections
import json
import math
import re
import sys

ROOT=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else Path(__file__).resolve().parents[2]
OUT=ROOT/'out/content-migration-20261118/visuals'
assertions=0
def require(condition,message):
    global assertions
    assertions+=1
    if not condition:raise AssertionError(message)
def read(path):
    def pairs(rows):
        result={}
        for k,v in rows:
            require(k not in result,f'duplicate JSON key {k}')
            result[k]=v
        return result
    return json.loads(Path(path).read_text(),object_pairs_hook=pairs)
functions=dict(sin=math.sin,cos=math.cos,min=min,max=max,choose=lambda c,a,b:a if c else b,ease=lambda x:(lambda a:a*a*(3-2*a))(min(1,max(0,x))))
programs={}
def evaluate(value,**clock):
    if isinstance(value,(float,int)):return value
    require(isinstance(value,str) and len(value)<=512,'bounded scalar source')
    if value not in programs:
        tree=ast.parse(re.sub(r'\bif\s*\(','choose(',value),mode='eval')
        allowed=(ast.Expression,ast.Constant,ast.Name,ast.Load,ast.BinOp,ast.UnaryOp,ast.Call,
                 ast.Add,ast.Sub,ast.Mult,ast.Div,ast.Mod,ast.USub,ast.UAdd)
        for node in ast.walk(tree):
            require(isinstance(node,allowed),'scalar uses arithmetic grammar only')
            if isinstance(node,ast.Name):require(node.id in set(functions)|{'t','age','radius','i','impact','low','blast','trigger','pi'},'scalar uses presentation clock only')
            if isinstance(node,ast.Call):require(isinstance(node.func,ast.Name) and node.func.id in functions,'scalar calls a native math primitive')
        programs[value]=compile(tree,'<visual-scalar>','eval')
    env=dict(t=0,age=0,radius=0,i=0,impact=0,low=0,blast=4,trigger=3,pi=math.pi,**functions)
    env.update(clock)
    result=eval(programs[value],{'__builtins__':{}},env)
    require(isinstance(result,(int,float)) and math.isfinite(result),'finite scalar sample')
    return result

core=read(ROOT/'assets/core/presentation/spells.json')
custom=read(ROOT/'tests/fixtures/visual-proof/visuals.json')
combined={key:core.get(key,[])+custom.get(key,[]) for key in ['effects','gestures','bindings','runes','projections']}
books={key:{row['id']:row for row in rows} for key,rows in combined.items()}
for key,rows in combined.items(): require(len(rows)==len(books[key]),'independent ID has no collision')

icons=read(ROOT/'assets/core/presentation/icons.json')
require((ROOT/'assets/icons/icon_recipes.json').read_bytes()==(ROOT/'assets/core/presentation/icons.json').read_bytes(),'all 172 stock procedural icon recipes retained byte-for-byte')
relevant=[row for row in icons['icons'] if row['category'] in ['class','ability','mount','status']]
icon_ids={row['subject'] for row in relevant}|{row['subject'] for row in read(ROOT/'tests/fixtures/visual-proof/icons.json')['icons']}
legacy={b.get('legacy_kind'):b for b in core['bindings'] if b.get('legacy_kind')}
require(set(legacy)==set(range(1,25)),'all 24 stock cast and gesture identities migrated')
for binding in combined['bindings']:
    for ref,book in [('cast','effects'),('impact','effects'),('gesture','gestures'),('rune','runes'),('projection','projections'),('fallback','projections')]:
        require(ref not in binding or binding[ref] in books[book],f'valid {ref} reference')
    require('icon' not in binding or binding['icon'] in icon_ids,'valid procedural icon reference')
max_expanded=0
scalar_fields=['radius','y','size','width','rotation','sides','inner','outer','spokes','spark_rise','tail_fraction']
for recipe in combined['effects']+combined['runes']:
    budget=0
    require(1<=len(recipe['operations'])<=64,'operation count bounded')
    for op in recipe['operations']:
        require(op['op'] in ['ring','rays','particle','stroke','cross','link','surface'],'native visual operation')
        count=op.get('repeat',1);require(1<=count<=128,'repeat bound')
        budget+=count*(128 if op['op'] in ['ring','rays','surface'] else 2)
        for t in [0,.05,.42,.88,1]:
            for impact in [0,1]:
                for low in [0,1]:
                    for i in set([0,count-1,7,23]):
                        clock=dict(t=t,age=t*.62,radius=3.7,i=i,impact=impact,low=low)
                        for key in scalar_fields:
                            if key in op:evaluate(op[key],**clock)
                        for key in ['a','b','color','spark_color']:
                            if key in op:
                                require(len(op[key])==3,'typed visual triple')
                                for value in op[key]:evaluate(value,**clock)
    require(budget<=4096,'expanded recipe budget')
    max_expanded=max(max_expanded,budget)

# Exact gesture transfer from the original C++ values saved as a compact fixture.
for baseline in read(ROOT/'tests/fixtures/stock_gestures_v1.json')['gestures']:
    recipe=books['gestures'][legacy[baseline['legacy_kind']]['gesture']]
    require(recipe['preparation']==baseline['preparation'] and recipe['release']==baseline['release'],f'exact original pose keys {baseline["kind"]}')

# Compare the original glyph's undraped strokes against prepared operations in
# flat, hyperbolic and spherical charts. The native draping algorithm is retained.
def original_glyph(size,trigger):
    lines=[]; turn=2*math.pi
    polar=lambda r,a:(r*math.cos(a),r*math.sin(a))
    def stroke(a,b,rim=False):lines.append((a,b,rim))
    def circle(c,r,n,rim=False):
        for i in range(n):
            a=polar(r,i*turn/n);b=polar(r,(i+1)*turn/n)
            stroke((c[0]+a[0],c[1]+a[1]),(c[0]+b[0],c[1]+b[1]),rim)
    circle((0,0),size,96,True);circle((0,0),trigger,80,True);circle((0,0),size*.065,20,True)
    for i in range(3):
        a=i*turn/3+turn/4;stroke(polar(trigger*.92,a),polar(trigger*.92,a+turn/3));circle(polar(trigger*.56,a+.22),size*.12,20)
    circle((size*.22,size*.14),size*.085,16);circle((-size*.22,size*.13),size*.094,16)
    for i in range(16):
        a=i*turn/16;tip=polar(size*.94,a);root=polar(size*.82,a+.035)
        stroke(tip,root);stroke(tip,polar(size*.87,a-.07));stroke(root,polar(size*.90,a+.081))
        if i%4==0:stroke(polar(trigger,a-.07),polar(trigger*.85,a));stroke(polar(trigger*.85,a),polar(trigger,a+.07))
        elif i%2==0:stroke(root,polar(size*.83,a-.08))
    return lines
def recipe_glyph(size,trigger):
    lines=[]
    for op in core['runes'][0]['operations']:
        for i in range(op.get('repeat',1)):
            ev=lambda v:evaluate(v,blast=size,trigger=trigger,i=i)
            a=op.get('a',[0,0,0]);a=(ev(a[0]),ev(a[2]))
            if op['op']=='stroke':
                b=op['b'];lines.append((a,(ev(b[0]),ev(b[2])),op.get('rim',False)))
            else:
                r=ev(op['radius']);n=int(ev(op['sides']))
                for j in range(n):
                    aa=j*2*math.pi/n;bb=(j+1)*2*math.pi/n
                    lines.append(((a[0]+r*math.cos(aa),a[1]+r*math.sin(aa)),(a[0]+r*math.cos(bb),a[1]+r*math.sin(bb)),op.get('rim',False)))
    return lines
def canonical(lines):return sorted(tuple(round(x,9) for point in [a,b] for x in point)+(rim,) for a,b,rim in lines)
for mode,radial in [('flat',lambda r:r),('hyperbolic',lambda r:68*math.tanh(r/68)),('spherical',lambda r:68*math.tan(r/68))]:
    require(canonical(original_glyph(radial(4),radial(3)))==canonical(recipe_glyph(radial(4),radial(3))),f'exact original glyph strokes in {mode} chart')

require('switch (effect.ability)' not in (ROOT/'src/view/renderer.cpp').read_text(),'renderer does not switch on ability identity')
require('switch (kind)' not in (ROOT/'src/view/actor_gesture.hpp').read_text(),'gesture evaluator does not switch on ability identity')
require('AbilityKind::' not in (ROOT/'src/ui/character_hud.cpp').read_text().split('const char *pool_name')[0],'HUD fallback art is independent of ability kind')
result=dict(state='passed',assertions=assertions,effects=len(core['effects']),gestures=len(core['gestures']),
 stock_bindings=len(core['bindings']),stock_icon_recipes=len(icons['icons']),stock_hud_icons=len(relevant),
 projections=len(core['projections']),fallback_glyphs=sum(r['id'].startswith('core:fallback_') for r in core['projections']),
 scalar_programs=len(programs),maximum_expanded_budget=max_expanded,
 checks=['strict JSON and reference checks','bounded clock samples','exact transfer of 24 pose key pairs','byte-identical 172 icon recipes',
         'exact stock rune strokes in flat, hyperbolic and spherical charts','independent namespaced visual/icon/glyph/projection references','no ability-art switches'],
 native='not run in this lane; qualification owns the shared compiler and native acceptance')
OUT.mkdir(parents=True,exist_ok=True)
(OUT/'cheap-checks.json').write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
