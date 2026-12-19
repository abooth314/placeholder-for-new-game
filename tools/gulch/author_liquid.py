"""Retain numeric Retail liquid footprints separately from decorative water M2s."""
import argparse,csv,hashlib,json,math
from pathlib import Path
from source_frame import to_chart,NORTH_AXIS,ORIGIN,WEST_SCALE,NORTH_SCALE
from author_terrain import write_if_changed
ROOT=Path(__file__).resolve().parents[2]


def main():
    p=argparse.ArgumentParser();p.add_argument('--reference-root',type=Path,required=True);args=p.parse_args()
    source=args.reference_root/'evidence/client/retail-70783-liquid.csv';rows=[];all_cells=0
    for r in csv.DictReader(source.open(encoding='utf-8-sig')):
        width=int(r['width']);height=int(r['height']);mask=int(r['mask_hex'],16)
        assert mask.bit_count()==int(r['active_cells'])
        for j in range(height):
            for i in range(width):
                if not(mask>>(j*width+i))&1:continue
                all_cells+=1
                col=(int(r['tile_col'])*16+int(r['chunk_col']))*8+int(r['col_offset'])+i
                row=(int(r['tile_row'])*16+int(r['chunk_row']))*8+int(r['row_offset'])+j
                x=1600*32/3-(row+.5)*100/24;y=1600*32/3-(col+.5)*100/24
                w,n=to_chart(x,y)
                if abs(w)>228 or abs(n)>354:continue
                assert float(r['min_surface_z'])==float(r['max_surface_z']),'Non-flat layer needs retained vertex heights'
                rows.append(dict(source_col=col,source_row=row,west=w,north=n,level_m=(float(r['min_surface_z'])-300)*.9144,
                                 source_liquid_type=int(r['liquid_type'])))
    rows.sort(key=lambda r:(r['source_row'],r['source_col']))
    text='// Numeric source water cells; tools/gulch/author_liquid.py.\n'
    text+='constexpr double source_nx=%.12f, source_ny=%.12f;\n'%NORTH_AXIS
    text+='constexpr double source_mid_x=%.12f, source_mid_y=%.12f, source_north_scale=%.12f;\n'%(*ORIGIN,NORTH_SCALE)
    text+='constexpr LiquidCell liquid_cells[]{\n'
    for r in rows:text+='    {%d, %d, %.6f},\n'%(r['source_col'],r['source_row'],r['level_m'])
    text+='};\n';write_if_changed(ROOT/'src/modes/gulch/liquid.inc',text)
    report=dict(schema=1,source_build='12.1.5.70783',source_evidence_id='evidence.client-retail-70783-liquid',
                source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),all_active_cells=all_cells,records=rows,
                copyright_sensitive=True,distribution_review_required=True,
                qualification='These are liquid declarations, not an invented river or lake. Native adapted ground can conceal a source cell. Runtime retains only shallow exposed intersections, up to .65m; existing native roads and all underground volumes retain their independently authored ground. Decorative waterwheel geometry is separate and unavailable.')
    write_if_changed(ROOT/'docs/warsong-gulch/liquid-fit.json',json.dumps(report,indent=2)+'\n')
    print(f'Authored {len(rows)} retained liquid cells from {all_cells} total active source cells.')


if __name__=='__main__':main()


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
