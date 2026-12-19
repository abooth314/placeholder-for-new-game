"""Editable vector land-cover controls, derived by explicit offline survey only."""
import json
import math
import hashlib
from pathlib import Path

HERE=Path(__file__).resolve().parent
KINDS={'road':0,'crop':1,'snow':2,'rock':3,'shore':4}
MINIMUM_AREA={'road':8,'crop':20,'snow':40,'rock':500,'shore':40}

def stable(path,text):
    if not path.exists() or path.read_text(encoding='utf-8')!=text:path.write_text(text,encoding='utf-8')

def import_survey(archive):
    source=archive/'data/landcover-vectors.json';raw=json.loads(source.read_text(encoding='utf-8'))
    selected=[r for r in raw['records'] if r['source_pixel_area']>=MINIMUM_AREA[r['cover']]]
    controls={'schema':1,'method':raw['method'],'source_step_units':raw['source_step_units'],
        'source_reference':'data/landcover-vectors.json',
        'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),
        'raw_source_inputs':raw['source_inputs'],
        'simplification_distance_source_units':raw['maximum_simplification_distance_units'],
        'copyright_sensitive':True,'distribution_review_required':True,
        'note':'Simplified numeric material outlines. No original alpha arrays, texture pixels, mesh or sound payload.',
        'records':selected}
    stable(HERE/'survey/landcover.json',json.dumps(controls,indent=2)+'\n')

def generate():
    from author_survey import native
    survey=json.loads((HERE/'survey/landcover.json').read_text(encoding='utf-8'))
    points=[];rings=[]
    for row in survey['records']:
        pp=[native(x,y)[:2] for x,y in row['points_xnorth_ywest']]
        lo=[min(p[i] for p in pp) for i in range(2)];hi=[max(p[i] for p in pp) for i in range(2)]
        rings.append(f'  {{{KINDS[row["cover"]]},{len(points)},{len(pp)},{{{lo[0]:.5f},{hi[0]:.5f},{lo[1]:.5f},{hi[1]:.5f}}}}},')
        points+=pp
    text='// Editable numeric outline controls; survey/landcover.json records sources and limits.\n'
    text+='constexpr Site cover_points[]{\n'+'\n'.join(f'  {{{x:.5f},{y:.5f}}},' for x,y in points)+'\n};\n'
    text+='constexpr CoverRing cover_rings[]{\n'+'\n'.join(rings)+'\n};\n'
    stable(HERE/'survey_landcover.inc',text)
    print('Land-cover controls:',len(rings),'rings,',len(points),'points')

if __name__=='__main__':
    import sys
    if len(sys.argv)>1:import_survey(Path(sys.argv[1]))
    generate()


# Keep generated numeric authoring controls in the actual runtime pack path.
if __name__ == '__main__':
    import pathlib as _landscape_paths
    import subprocess as _landscape_process
    import sys as _landscape_python
    _landscape_script = next(parent / 'tools' / 'pack-landscape.py'
        for parent in _landscape_paths.Path(__file__).resolve().parents
        if (parent / 'tools' / 'pack-landscape.py').is_file())
    _landscape_process.run([_landscape_python.executable, str(_landscape_script), '--migrate'],
                           cwd=_landscape_script.parent.parent, check=True)
