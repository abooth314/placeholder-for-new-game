"""Fit editable survey stations and scenery anchors; never import a client mesh.

Only this authoring command reads the removable archive. The native executable
uses the retained station recipe and project-authored procedural asset families.
"""
from pathlib import Path
import argparse, csv, gzip, hashlib, json, math, struct

REPO = Path(__file__).resolve().parents[2]
OUT = REPO / 'src/modes/saltwake'
SCALE = .22

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Isle of Conquest'))
    args = ap.parse_args()
    root = args.archive / 'evidence/client/build-12.1.5.70783'
    raw = gzip.decompress((root / 'heights.f32.gz').read_bytes())
    chunks = list(csv.DictReader((root / 'chunks.csv').open(encoding='utf-8')))
    lookup = {(int(c['tile_col'])*16+int(c['chunk_col']), int(c['tile_row'])*16+int(c['chunk_row'])): i
              for i,c in enumerate(chunks)}
    def height(east, north):
        col=(1600/3*32-east*-1)/(100/3)
        row=(1600/3*32-north)/(100/3)
        key=math.floor(col), math.floor(row)
        index=lookup.get(key)
        if index is None: return -160.
        h=struct.unpack_from('<145f',raw,index*580)
        cf=(col-key[0])*8; rf=(row-key[1])*8
        ci=min(7,int(cf)); ri=min(7,int(rf)); u=cf-ci; v=rf-ri; idx=ri*17+ci
        tl,tr,bl,br,mid=h[idx],h[idx+1],h[idx+17],h[idx+18],h[idx+9]
        if v<=u and v<=1-u: z=tl*(1-u-v)+tr*(u-v)+mid*2*v
        elif u<=v and u<=1-v: z=tl*(1-v-u)+bl*(v-u)+mid*2*u
        elif u>=v and u>=1-v: z=tr*(u-v)+br*(u+v-1)+mid*2*(1-u)
        else: z=bl*(v-u)+br*(v+u-1)+mid*2*(1-v)
        return max(-180., min(350., z))
    east=list(range(-200,2601,20)); north=list(range(-200,2001,20))
    stations=[round(height(e,n),3) for n in north for e in east]
    data={'schema':1,'source_id':'src.client-retail-70783','source_build':'12.1.5.70783',
          'copyright_sensitive':True,'distribution_review_required':True,
          'coordinate_mapping':{'east_m':'(-source_Y_west - 800) * 0.22',
             'north_m':'(source_X_north - 800) * 0.22','height_m':'source_Z_up * 0.22',
             'curvature_radius_m':1024,'interpretation':'Fermi coordinates, not physical global distances'},
          'station_spacing_source_units':20,'east_source_range':[-200,2600],'north_source_range':[-200,2000],
          'width':len(east),'height':len(north),'height_stations_source_units':stations,
          'construction':'Bilinear control surface with native keep foundations and authored road grades; no client triangles.',
          'inputs':{name:hashlib.sha256((root/name).read_bytes()).hexdigest()
                    for name in ('chunks.csv','heights.f32.gz','placements.csv')}}
    (OUT/'survey.json').write_text(json.dumps(data,separators=(',',':'))+'\n',encoding='utf-8')
    text=['// Generated editable control stations. tools/isle/fit_survey.py; see survey.json.','#pragma once',
          '#include <array>','namespace curved::saltwake::survey {',
          f'inline constexpr unsigned width={len(east)}, depth={len(north)};',
          f'inline constexpr std::array<float,{len(stations)}> heights{{']
    for i in range(0,len(stations),16): text.append(','.join(f'{x:.3f}f' for x in stations[i:i+16])+',')
    text+=['};','} // namespace curved::saltwake::survey']
    (OUT/'survey.hpp').write_text('\n'.join(text)+'\n',encoding='utf-8')
    placements=list(csv.DictReader((root/'placements.csv').open(encoding='utf-8')))
    scenery_models=json.loads((root/'scenery-models.json').read_text(encoding='utf-8'))['records']
    dimensions={int(m['file_data_id']):m.get('static_vertex_size_xyz_local') for m in scenery_models}
    world_models=json.loads((root/'models.json').read_text(encoding='utf-8'))['models']
    dimensions.update({int(m['file_data_id']):m['size_xyz_local'] for m in world_models})
    selected=[]; cells=set(); counts={}
    for p in placements:
        path=p['source_path'].lower();leaf=path.rsplit('/',1)[-1];e=-float(p['y_west']); n=float(p['x_north'])
        if not (-200<e<2600 and -200<n<2000): continue
        family=None
        if p['kind']=='wmo':
            if int(p['file_data_id'])==307950: family='orc_bridge'
            elif int(p['file_data_id'])==115534: family='radio'
            elif int(p['file_data_id'])==107113: family='prison_longhouse'
            elif int(p['file_data_id'])==107103: family='prison_headquarters'
            elif int(p['file_data_id'])==107117: family='prison_pit'
            elif int(p['file_data_id'])==107133: family='prison_drain'
            elif 'shipwreck' in path: family='wreck'
            elif 'scarlet_onslaught_ship' in path: family='shore_ship'
            elif 'prison' in path: family='prison'
            elif 'vrykul' in path and any(s in path for s in ('dwelling','tower','longhouse')): family='vrykul'
            elif 'cave' in path: family='cave'
        elif int(p['file_data_id'])==193479: family='pine' # Silvermyst narrow conifer, verified reference model.
        elif int(p['file_data_id']) in (309495,309496): family='oil_derrick'
        elif int(p['file_data_id'])==307576: family='oil_tank'
        elif int(p['file_data_id'])==307448: family='broken_stack'
        elif 'torch' in leaf or 'campfire' in leaf: family='fire'
        elif 'firewall' in leaf or '_fires_' in leaf: family='effect'
        elif any(s in leaf for s in ('burnt','dead','stump')): family='burnt'
        elif any(s in leaf for s in ('pinetree','fir_tree','spruce','pine_')): family='pine'
        elif 'palm' in leaf: family='palm'
        elif any(s in leaf for s in ('bush','grass','aloe','fern')): family='shrub'
        elif 'tree' in leaf: family='tree'
        elif any(s in leaf for s in ('rock','boulder')): family='rock'
        elif 'tent' in leaf: family='camp'
        elif 'crane' in leaf: family='crane'
        elif any(s in leaf for s in ('wagon','cart')): family='wagon'
        elif 'barrel' in leaf: family='barrel'
        elif 'crate' in leaf or 'hellfiresupplies' in leaf: family='crate'
        if family is None: continue
        cell=(family,int(e//32),int(n//32),p['placement_id'] if p['kind']=='wmo' else '')
        if cell in cells: continue
        if counts.get(family,0)>=650: continue
        cells.add(cell);counts[family]=counts.get(family,0)+1
        size=dimensions.get(int(p['file_data_id']))
        source_scale=float(p['scale']);target_height=size[2]*source_scale*SCALE if size else None
        recipe_height={'tree':7.4,'pine':7.4,'palm':8.7,'burnt':6.5,'shrub':1.,'rock':5.,
            'barrel':1.1,'crate':1.,'wagon':1.7,'crane':5.5,'camp':2.3,'prison':9.,
            'oil_derrick':22.,'oil_tank':5.81,'broken_stack':30.6}.get(family)
        native_scale=max(.08,min(4.,target_height/recipe_height)) if recipe_height and target_height else source_scale
        selected.append({'id':'placement.retail.'+p['placement_id'],'source_path':p['source_path'],
             'fdid':int(p['file_data_id']),'family':family,'north':n,'west':-e,'up':float(p['z_up']),
             'yaw_deg':float(p['rotation_adt_y_deg']),'scale':source_scale,'model_size_xyz_source':size,
             'target_height_m':target_height,'native_scale':native_scale})
    (OUT/'scenery-survey.json').write_text(json.dumps({'schema':1,'source_id':'src.client-retail-70783',
        'copyright_sensitive':True,'distribution_review_required':True,'selection':'One candidate per 32-source-unit cell/family; runtime clearance omissions are explicit.',
        'records':selected},indent=2)+'\n',encoding='utf-8')
    lines=['// Source-derived numeric anchors; procedural families are project-authored.','#pragma once',
        '#include <array>','namespace curved::saltwake::survey {',
        'struct Scenery { const char *id,*family; double north,west,up,yaw,scale; };',
        f'inline constexpr std::array<Scenery,{len(selected)}> scenery{{{{']
    for p in selected:
        lines.append('{"%s","%s",%.5f,%.5f,%.5f,%.5f,%.5f},'%(p['id'],p['family'],p['north'],p['west'],p['up'],p['yaw_deg'],p['native_scale']))
    lines+=['}};','}']
    (OUT/'scenery-survey.hpp').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    route_records=json.loads((args.archive/'data/routes.json').read_text(encoding='utf-8'))['records']
    lines=['#pragma once','#include <array>','namespace curved::saltwake::survey {']
    for rid,name in [('route.airship.1248','alliance_route'),('route.airship.1252','horde_route')]:
        r=next(r for r in route_records if r['id']==rid); pts=r['points_world_xyz']
        lines.append(f'inline constexpr std::array<std::array<double,3>,{len(pts)}> {name}{{{{')
        lines += ['{%.6f,%.6f,%.6f},'%tuple(p) for p in pts];lines.append('}};')
    lines.append('}')
    (OUT/'ship-survey.hpp').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    liquids=[]
    with gzip.open(root/'liquid-cells.jsonl.gz','rt',encoding='utf-8') as stream:
        for line in stream:
            record=json.loads(line)
            if record['type']!=1: break # Archive is grouped by ascending liquid type.
            liquids.append((record['cell_col']*65536+record['cell_row'],
                record['layers_min_max_object'][0][0],record['terrain_center_z']))
    liquids.sort()
    (OUT/'liquids.json').write_text(json.dumps({'schema':1,'source_id':'src.client-retail-70783',
        'copyright_sensitive':True,'distribution_review_required':True,
        'input_sha256':hashlib.sha256((root/'liquid-cells.jsonl.gz').read_bytes()).hexdigest(),
        'cell_width_source_units':25/6,'columns':['cell_col*65536+cell_row','surface_z','bed_z'],
        'cells':liquids},separators=(',',':'))+'\n',encoding='utf-8')
    lines=['// Numeric liquid control cells; no client mesh or texture.','#pragma once','#include <array>',
        'namespace curved::saltwake::survey {','struct Liquid { unsigned key; float level,bed; };',
        f'inline constexpr std::array<Liquid,{len(liquids)}> liquids{{{{']
    for key,level,bed in liquids:lines.append('{%d,%.6ff,%.6ff},'%(key,level,bed))
    lines+=['}};','}']
    (OUT/'liquids.hpp').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    fort_models={307597:0,115016:0,115022:0,306970:0,306972:0,306967:0,319942:0,
                 307449:1,115305:1,115306:1,115309:1,307939:1,312344:1}
    gate_order={4330161:0,4330162:1,4330163:2,4307703:0,4307704:1,4307705:2}
    fort=[]
    for record in placements:
        fdid=int(record['file_data_id'])
        if record['kind']!='wmo' or fdid not in fort_models:continue
        fort.append({'id':int(record['placement_id']),'model':fdid,'team':fort_models[fdid],
            'gate':gate_order.get(int(record['placement_id']),-1),'north':float(record['x_north']),
            'west':float(record['y_west']),'up':float(record['z_up']),'yaw':float(record['rotation_adt_y_deg'])})
    model_rows=world_models
    models=[{'id':m['file_data_id'],'bounds_xyz':m['bounds_local'],'size_xyz':m['size_xyz_local']}
            for m in model_rows if m['file_data_id'] in fort_models]
    (OUT/'fort-survey.json').write_text(json.dumps({'schema':1,'source_id':'src.client-retail-70783',
        'copyright_sensitive':True,'distribution_review_required':True,'models':models,'placements':fort},indent=2)+'\n',encoding='utf-8')
    lines=['// Numeric source anchors only. Native shapes are authored independently.','#pragma once','#include <array>',
        'namespace curved::saltwake::survey {',
        'struct FortPiece { unsigned id,model,team; int gate; double north,west,up,yaw; };',
        f'inline constexpr std::array<FortPiece,{len(fort)}> forts{{{{']
    for p in fort:lines.append('{%d,%d,%d,%d,%.6f,%.6f,%.6f,%.6f},'%(p['id'],p['model'],p['team'],p['gate'],p['north'],p['west'],p['up'],p['yaw']))
    lines+=['}};','}']
    (OUT/'fort-survey.hpp').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(json.dumps({'stations':len(stations),'scenery_candidates':len(selected),'families':counts}))

if __name__=='__main__': main()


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
