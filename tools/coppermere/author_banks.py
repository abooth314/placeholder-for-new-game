"""Original ADT fan banks around the accepted immutable freshwater mask."""
from pathlib import Path
import argparse, collections, gzip, hashlib, json, re, struct, sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from author_fidelity import author

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--archive', type=Path, default=Path('D:/Battleground Research/Arathi Basin'))
    parser.add_argument('--receipt', type=Path, required=True)
    args = parser.parse_args()
    source = args.archive / 'documents/tbc-anniversary-69546/terrain-height-array.f32.gz'
    mask_path = ROOT / 'src/modes/coppermere/water_survey.inc'
    height = struct.unpack('<593920f', gzip.decompress(source.read_bytes()))
    pattern = r'\{(\d+), (\d+), (\d+), \d+, \d+, \{\{[^}]+\}\}\}'
    mask = {(int(c),int(r)):int(b) for c,r,b in re.findall(pattern,mask_path.read_text()) if int(b)}
    assert len(mask) == 3868
    distance = {p:0 for p in mask}
    nearest = dict(mask)
    frontier = set(mask)
    for ring in range(1,5):
        following = set()
        for c,r in sorted(frontier):
            for dc in [-1,0,1]:
                for dr in [-1,0,1]:
                    at = c+dc,r+dr
                    if at not in distance:
                        distance[at] = ring
                        nearest[at] = nearest[(c,r)]
                        following.add(at)
                    elif distance[at] == ring:
                        nearest[at] = min(nearest[at],nearest[(c,r)])
        frontier = following
    def vertex_weight(c,r):
        reach = min(distance.get((c+dc,r+dr),5) for dc in [-1,0] for dr in [-1,0])
        return [255,255,255,128,0,0][reach]
    def bed(c,r):
        cc,rr=c//8,r//8
        if not (448<=cc<512 and 448<=rr<512):
            raise ValueError('Bank exceeds the pinned original ADT extent')
        k=((rr-448)*64+cc-448)*145+(r%8)*17+c%8
        return [round(1000*(2.18+.9144*(height[k+i]+64.5))) for i in [0,1,18,17,9]]
    records=[];bounds=[]
    step=25/6;origin=512*step*8
    for (c,r),ring in sorted(distance.items(),key=lambda p:(p[0][1],p[0][0])):
        if not ring:
            continue
        weights=[vertex_weight(c+dc,r+dr) for dc,dr in [(0,0),(1,0),(1,1),(0,1)]]
        if not max(weights):
            continue
        weights.append(round(sum(weights)/4))
        records.append((c,r,nearest[(c,r)],ring,bed(c,r),weights))
        for dc,dr in [(0,0),(1,0),(1,1),(0,1),(.5,.5)]:
            bounds.append(author(origin-(r+dr)*step,origin-(c+dc)*step))
    left=min(x[0] for x in records);right=max(x[0] for x in records)
    bottom=min(x[1] for x in records);top=max(x[1] for x in records)
    east=[p[0] for p in bounds];north=[p[1] for p in bounds]
    lines=['// Original 2.5.6.69546 ADT fan banks; accepted wet-mask data is separate and unchanged.',
           '// Full source banks through two dry cell rings; shared vertex weights fade across two further rings.',
           f'constexpr int bank_first_col={left}, bank_first_row={bottom}, bank_columns={right-left+1}, bank_rows={top-bottom+1};',
           'constexpr std::array bank_bounds{'+','.join(f'{v:.8f}' for v in [min(east)-2,max(east)+2,min(north)-2,max(north)+2])+'};',
           'constexpr BankCell bank_cells[]{']
    for c,r,body,ring,values,weights in records:
        lines.append('    {%d,%d,%d,{{%s}},{{%s}}}, // ring %d'%(c,r,body,','.join(map(str,values)),','.join(map(str,weights)),ring))
    lines.append('};')
    target=ROOT/'src/modes/coppermere/bank_survey.inc'
    target.write_text('\n'.join(lines)+'\n')
    receipt=dict(build='2.5.6.69546',derivation='Original unquantized ADT four-fan samples around the accepted source MH2O mask; millimetre native normal heights, 0.9144 m/unit and existing nonlinear horizontal fit.',
        source_height_sha256=sha(source),accepted_mask_sha256=sha(mask_path),compiled_bank_sha256=sha(target),
        mask_cells=len(mask),bank_cells=len(records),ring_counts=dict(collections.Counter(x[3] for x in records)),
        normal_height_quantization_m=.001,bank_bounds_author=[min(east),max(east),min(north),max(north)],
        blend='Shared corner weights are 1 through two dry cell rings, then 128/255 and zero at the next two outward vertex rings. Centre weight is the average of its four corners. Original wet cells are excluded from this new table.',
        runtime_order='After inferred rock relief, before roads/pads/foundations; existing authoritative water_bed remains last, followed only by the accepted Stable dry approach refit.',
        copyright_sensitive=True,distribution_review_required=True,
        limitations=['Normal heights reconstruct static source terrain, not source live collision.','Source dry-bank corrections can be superseded by declared native routes, pads and building foundations.'])
    args.receipt.parent.mkdir(parents=True,exist_ok=True)
    args.receipt.write_text(json.dumps(receipt,indent=2)+'\n')
    print('Authored',len(records),'dry-bank fan cells;',len(mask),'wet-mask cells retained separately')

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
