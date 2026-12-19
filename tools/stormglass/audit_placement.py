"""Independently join pinned client names/positions to a native render receipt.

Authoring/review only. Does not import the source-to-native generator or write
game data. Pillow is supplied by the archive's pinned research dependencies.
"""
from pathlib import Path
import argparse, csv, hashlib, json, math, sys

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive',type=Path,required=True);p.add_argument('--capture',type=Path,required=True)
    p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    sys.path.insert(0,str(a.archive/'tools/python-libs'))
    from PIL import Image,ImageDraw,ImageFont
    a.output.mkdir(parents=True,exist_ok=True)
    data=json.loads((a.capture/'stormglass/match.json').read_text(encoding='utf-8'))
    refs=json.loads((a.archive/'data/orientation-audit.json').read_text(encoding='utf-8'))['records']
    refs=[r for r in refs if r['id'].startswith('orientation.site-')]
    rows=[];errors=[]
    # Derive screen ordering from client X=north,Y=west and a positive scalar
    # fit. Do not use the game's source() helper or compiled placement file.
    def native(x,y,z=1159.508506):return [(.65*1569.054688)-.65*y,.65*x-(.65*2174.782227),.65*(z-1159.508506)]
    def heading(e,n,bearing):
        # Independent Lorentz calculation. A log's common scalar and its
        # component parallel to the origin cancel in the e/n dot ratio.
        def point(e,n):return [math.cosh(e/256)*math.cosh(n/256),math.sinh(e/256),0.,math.cosh(e/256)*math.sinh(n/256)]
        b=point(e,n);q=point(e+.3*math.sin(bearing),n+.3*math.cos(bearing))
        total=[1+b[0],b[1],0.,b[3]]
        east=[(1. if i==1 else 0.)+total[i]*b[1]/(1+b[0]) for i in range(4)]
        north=[(1. if i==3 else 0.)+total[i]*b[3]/(1+b[0]) for i in range(4)]
        dot=lambda u,v:-u[0]*v[0]+sum(x*y for x,y in zip(u[1:],v[1:]))
        return math.atan2(dot(q,east),dot(q,north))
    poses=list(csv.DictReader((a.archive/'evidence/client/12.1.5.70783-map566/placements.csv').open(encoding='utf-8')))
    aperture_records=json.loads((a.archive/'data/fidelity-apertures.json').read_text())['records']
    aperture_by_fdid={r['file_data_id']:r for r in aperture_records}
    for ref,actual in zip(refs,data['native_sites']):
        expected=native(*ref['reference_xy']);at=actual['root_native_fermi']
        error=math.hypot(at[0]-expected[0],at[1]-expected[1]);errors.append(error)
        row=dict(subject=ref['client_area_name'],native_name=actual['display_name'],
            source_ids=ref['source_ids'],reference_id=ref['id'],placement_ids=ref['matching_placement_ids'],
            expected_source_xy=ref['reference_xy'],expected_native_en=expected[:2],actual_native_en=at[:2],error_m=error,
            expected_quadrant=('N' if expected[1]>0 else 'S')+('E' if expected[0]>0 else 'W'),
            source_enum=ref['historical_source_enum'],native_index=actual['native_index'],graveyard_id=actual['source_graveyard_id'],
            finding='Identity, quadrant and owning array agree; no world relocation required',correction='None')
        if actual['native_index']!=2:
            pose=next(p for p in poses if p['kind']=='wmo' and int(p['file_data_id'])==ref['file_data_id'])
            model_aperture=aperture_by_fdid.get(ref['file_data_id'])
            offset=model_aperture['native_recipe_forward_offset_degrees'] if model_aperture else 0.
            expected_heading=heading(*expected[:2],math.radians(offset-float(pose['rotation_adt_y_deg'])))
            yaw_error=math.remainder(actual['root_native_heading']-expected_heading,2*math.pi)
            assert abs(yaw_error)<1e-7,(actual['site'],pose['rotation_adt_y_deg'],expected_heading,actual['root_native_heading'],yaw_error)
            row.update(expected_native_heading=expected_heading,actual_native_heading=actual['root_native_heading'],heading_error_rad=yaw_error,
                       heading_qualification='Source yaw through independent Lorentz tangent-frame calculation; source WMO tilt remains an upright-recipe approximation')
            if model_aperture:
                row.update(prior_native_chart_bearing_degrees=model_aperture['prior_native_chart_bearing_degrees'],
                    corrected_native_chart_bearing_degrees=model_aperture['correct_native_chart_bearing_degrees'],
                    correction_chart_degrees=model_aperture['correction_degrees'],
                    correction='Correct model-specific entrance basis and source yaw sign; rotate procedural shell and its terrain approach together',
                    finding='Root/identity retained; confirmed entrance-heading discrepancy corrected',
                    aperture_reference_id=model_aperture['id'])
        rows.append(row)
    for actual in data.get('native_annexes',[]):
        ref=aperture_by_fdid[actual['source_fdid']];pose=ref['pose'];at=actual['root_native_fermi']
        expected=native(float(pose['x_north']),float(pose['y_west']),float(pose['z_up']))
        expected_heading=heading(*expected[:2],math.radians(ref['correct_native_chart_bearing_degrees']))
        error=math.remainder(actual['root_native_heading']-expected_heading,2*math.pi)
        assert math.dist(at,expected)<.002 and abs(error)<1e-7,(actual['id'],error)
        rows.append(dict(subject=actual['id']+' entrance',reference_id=ref['id'],source_ids=ref['source_ids'],
            expected_native=expected,actual_native=at,expected_native_heading=expected_heading,actual_native_heading=actual['root_native_heading'],
            correction_chart_degrees=ref['correction_degrees'],prior_native_chart_bearing_degrees=ref['prior_native_chart_bearing_degrees'],
            corrected_native_chart_bearing_degrees=ref['correct_native_chart_bearing_degrees'],heading_error_rad=error,
            finding='Confirmed entrance-heading discrepancy corrected',
            correction='Rotate hut shell, doorway, paving/steps, room and terrain cap together; retain source root'))
    for ref,actual in zip(refs,data['native_sites']):
        raw=ref['graveyard_row'];expected=native(*(float(raw['Loc_'+str(i)]) for i in range(3)))
        at=actual['graveyard_native_fermi'];error=math.hypot(at[0]-expected[0],at[1]-expected[1]);assert error<.002
        rows.append(dict(subject=ref['client_area_name']+' graveyard',reference_id='safe.'+str(ref['graveyard_id']),
            source_ids=['src.db2-retail-8.1.5'],source_build='8.1.5.29683',expected_native=expected,actual_native=at,error_m=error,
            finding='Correct named objective yard; native terrain/support owns foot height',correction='None',
            native_height_difference_m=at[2]-expected[2]))
    homes=json.loads((a.archive/'data/anchors.json').read_text(encoding='utf-8'))['records']
    for faction,safe_id in zip(data['native_factions'],[1103,1104]):
        raw=next(r for r in homes if r['id']=='safe.'+str(safe_id));expected=native(*raw['xyz'])
        actual=faction.get('home_graveyard_native_fermi')
        if actual:
            assert math.dist(actual,expected)<.001
            rows.append(dict(subject=faction['source_name']+' start/home fallback',reference_id=raw['id'],source_ids=raw['source_ids'],
                expected_native=expected,actual_native=actual,previous_native=faction['previous_fallback_landing_native_fermi'],
                finding='Starting identity/color/home pair agree; lower-landing resurrection was a placement discrepancy',
                correction='Return fallback waves to supported shelf slots and resume launch egress',
                source_build='8.1.5.29683; destination table, not a current live selection test'))
    standards_path=a.archive/'data/fidelity-standards.json';standard_checks=[]
    if standards_path.exists():
        standards={r['id'].split('.')[-1]:r for r in json.loads(standards_path.read_text())['records']}
        for ref,actual in zip(refs,data['native_sites']):
            for standard in actual.get('standards',[]):
                guid=standard['name'].rsplit(' ',1)[1];r=standards[guid];expected=native(*r['source_xyh']);at=standard['native_fermi']
                assert r['site_key']==ref['id'].removeprefix('orientation.site-') and math.dist(expected[:2],at[:2])<.002
                assert standard['owner']==data['frames'][-1]['court_owners'][actual['native_index']]
                expected_heading=heading(*expected[:2],-r['orientation'])
                assert abs(math.remainder(standard['native_heading']-expected_heading,2*math.pi))<1e-7
                standard_checks.append(dict(reference_id=r['runtime_reference_id'],native_name=standard['name'],site=actual['site'],
                    expected_native=expected,actual_native=at,owner=standard['owner'],reported_verified_build=r['reported_verified_build']))
    candidates=[]
    for swap in [False,True]:
        for se in [-1,1]:
            for sn in [-1,1]:
                residual=0.
                for ref,at in zip(refs,data['native_sites']):
                    e,n,_=native(*ref['reference_xy']);e,n=(n,e) if swap else (e,n)
                    residual+=(se*e-at['root_native_fermi'][0])**2+(sn*n-at['root_native_fermi'][1])**2
                candidates.append(dict(swap_axes=swap,east_sign=se,north_sign=sn,rms_chart_error_m=math.sqrt(residual/4)))
    candidates.sort(key=lambda r:r['rms_chart_error_m'])
    assert max(errors)<.002 and candidates[0]['rms_chart_error_m']<.002
    assert candidates[1]['rms_chart_error_m']>100
    frame=next(f for f in data['frames'] if f['name']=='05b-central-layout');projected=frame['projections']
    origin=projected['flag']['pixel'];east=projected['east_probe']['pixel'];north=projected['north_probe']['pixel']
    assert east[0]>origin[0] and north[1]<origin[1],'Native render view is mirrored or not north up'
    for i,site in enumerate(data['native_sites']):
        pixel=projected[site['site']]['pixel']
        assert (pixel[0]<origin[0])==(i in [0,2]) and (pixel[1]<origin[1])==(i<2)
    first=data['frames'][0]
    assert first['court_owners']==[-1]*4,'Normal initial ownership mismatch'
    if 'roster' in first:
        assert len(first['roster'])==30 and all(sum(r['team']==team for r in first['roster'])==15 for team in [0,1])
        assert all((r['fermi'][1]>0)==(r['team']==0) for r in first['roster'])
    # Full square atlas was formerly compressed into a rectangular canvas.
    # Record the measured error and its correction, separately from geometry.
    rows.append(dict(subject='Paper map east/west scale',expected='1 chart metre has equal horizontal/vertical pixel length',
        actual_before=f"Horizontal scale was {data['paper_map_aspect']:.9f} of vertical scale",
        correction='Crop square atlas to strip east bounds, project markers directly from strip bounds',
        finding='Confirmed projection defect; corrected in mode-owned PaperMap',
        atlas_u=data['paper_map_atlas_u'],source_ids=['src.db2-retail-12.1.5']))
    font=ImageFont.truetype('C:/Windows/Fonts/consola.ttf',18)
    small=ImageFont.truetype('C:/Windows/Fonts/consola.ttf',15)
    def label(d,xy,text,color=(248,235,202),f=font):
        box=d.multiline_textbbox(xy,text,font=f,spacing=3)
        d.rectangle((box[0]-5,box[1]-4,box[2]+5,box[3]+4),fill=(12,17,25))
        d.multiline_text(xy,text,font=f,fill=color,spacing=3)
    im=Image.open(a.capture/'stormglass/05b-central-layout.bmp').convert('RGB');draw=ImageDraw.Draw(im)
    for i,site in enumerate(data['native_sites']):
        x,y=projected[site['site']]['pixel'];left=i in [0,2]
        labelx=max(12,x-385) if left else min(im.width-365,x+44);labely=y+(-67 if i<2 else 15)
        draw.ellipse((x-6,y-6,x+6,y+6),outline='white',width=2)
        draw.line((x,y,labelx+(345 if left else 0),labely+20),fill='white',width=2)
        label(draw,(labelx,labely),f"{site['source_name']} | {site['display_name']}\nN{site['native_index']} -> source enum {site['historical_source_enum']} | GY {site['source_graveyard_id']}")
    for key,text,color in [('alliance_start','Alliance / Aurora | north',(105,175,255)),('horde_start','Horde / Cinder | south',(255,115,115)),('flag','Central flag',(255,215,100))]:
        x,y=projected[key]['pixel'];draw.ellipse((x-6,y-6,x+6,y+6),outline=color,width=2);label(draw,(x+15,y-12),text,color)
    label(draw,(18,18),'N ^    E >  | actual native renderer, labeled from its camera projection')
    label(draw,(18,im.height-56),'Normal 15v15; all four objectives initially neutral. H3 perspective; source and native chart distances differ.',f=small)
    im.save(a.output/'native-north-up-labeled.jpg',quality=94)
    src=Image.open(a.archive/'evidence/atlas/fidelity-20261118/source-north-up-labeled.jpg')
    sheet=Image.new('RGB',(2000,1250),(15,19,27));d=ImageDraw.Draw(sheet)
    src.thumbnail((900,1170));im.thumbnail((1080,990));sheet.paste(src,((900-src.width)//2,60));sheet.paste(im,(910,190))
    label(d,(24,14),'Source client labels + native camera/owning arrays | orientation audit')
    label(d,(930,1100),'Source: dated minimap art + pinned client names/poses.\nNative: actual rendered frame and runtime arrays.\nNo site swap/mirror; four model entry headings and paper-map compression corrected.',f=small)
    sheet.save(a.output/'placement-comparison.jpg',quality=93)
    if data.get('native_annexes'):
        comparison=Image.new('RGB',(1680,2240),(15,19,27));dd=ImageDraw.Draw(comparison)
        for index,(source_key,native_key,compound) in enumerate([
            ('draenei','shattercourt','shattercourt'),('blood-elf','saffron','saffron'),
            ('hut-small','ruined_hut_small','shattercourt'),('hut-large','ruined_hut_large','shattercourt')]):
            source_image=Image.open(a.archive/f'evidence/atlas/fidelity-20261118/{source_key}-ground-plan.jpg').convert('RGB')
            shot=next(f for f in data['frames'] if f['name']=='compound-north-up-'+compound)
            native_image=Image.open(a.capture/f'stormglass/compound-north-up-{compound}.bmp').convert('RGB')
            nd=ImageDraw.Draw(native_image);probes=shot['projections']
            root=probes['root-'+native_key]['pixel'];entry=probes['entry-'+native_key]['pixel']
            nd.line([tuple(root),tuple(entry)],fill=(110,250,170),width=4)
            nd.ellipse((entry[0]-6,entry[1]-6,entry[0]+6,entry[1]+6),fill=(110,250,170))
            label(nd,(20,20),native_key+' | native fixed north-up view; green = actual entrance')
            source_image.thumbnail((800,510));native_image.thumbnail((850,535))
            y=index*560;comparison.paste(source_image,(0,y+34));comparison.paste(native_image,(815,y+34))
            label(dd,(16,y+7),'Source: '+source_key+' ordinary low geometry | source/previous-front arrows')
        comparison.save(a.output/'entrance-comparison.jpg',quality=94)
    receipt=dict(ok=True,reference_build='12.1.5.70783',reference_queue='normal 15v15',source_audit=str(a.archive/'data/orientation-audit.json'),
        native_receipt_sha256=hashlib.sha256((a.capture/'stormglass/match.json').read_bytes()).hexdigest(),
        rows=rows,standard_checks=standard_checks,transform_candidates=candidates,initial_owners=first['court_owners'],native_factions=data['native_factions'],
        camera_axis_probes=projected,maximum_site_chart_error_m=max(errors),
        limitation='Root chart fit is not an equality of induced route length or perspective. Start heights/ramps and roof access remain documented native adaptations. Historical graveyard records are qualified by their build.')
    (a.output/'placement-audit.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
    with (a.output/'placement-audit.csv').open('w',encoding='utf-8',newline='') as f:
        w=csv.writer(f);w.writerow(['source site','native label','expected quadrant','source enum','native index','graveyard ID','chart error m','prior chart bearing degrees','correct chart bearing degrees','heading correction degrees','finding','correction'])
        for r in rows:w.writerow([r['subject'],r.get('native_name',''),r.get('expected_quadrant',''),r.get('source_enum',''),r.get('native_index',''),r.get('graveyard_id',''),r.get('error_m',''),r.get('prior_native_chart_bearing_degrees',''),r.get('corrected_native_chart_bearing_degrees',''),r.get('correction_chart_degrees',''),r['finding'],r['correction']])
    evidence=a.output/'frames';evidence.mkdir(exist_ok=True)
    for p in a.capture.rglob('*.bmp'):
        Image.open(p).convert('RGB').save(evidence/(p.stem+'.jpg'),quality=91)
    print('Placement audit passed; maximum root chart error',max(errors),'m; next mirror/rotation RMS',candidates[1]['rms_chart_error_m'],'m')

if __name__=='__main__':main()
