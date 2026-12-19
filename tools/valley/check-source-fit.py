#!/usr/bin/env python3
"""Compare research anchors in a proposed Fermi map, without inspecting runtime placements."""
import argparse
import itertools
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_INPUT = ROOT / 'assets/valley/source-anchors.json'
DEFAULT_OUTPUT = ROOT / 'out/valley-source-fidelity-20261120/source-fit.json'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, default=DEFAULT_INPUT)
    parser.add_argument('--output', type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    data = json.loads(args.input.read_text(encoding='utf-8'))
    f = data['fermi']
    radius = f['radius_m']
    scale = data['source_unit_to_native_m']
    anchors = {item['id']: item for item in data['anchors']}
    markers = [a for a in data['anchors'] if a['role'] == 'client AreaPOI map marker']
    if len(markers) != 17 or radius <= 0 or scale <= 0:
        raise ValueError('Expected 17 markers and positive scale and radius')

    def pair(a, b):
        x1, y1, z1 = a['xyz']
        x2, y2, z2 = b['xyz']
        e1, e2 = scale * (f['source_origin_y'] - y1), scale * (f['source_origin_y'] - y2)
        dn = scale * (x1 - x2)
        planar = scale * math.hypot(x1 - x2, y1 - y2)
        # cosh(d/R)-1 written with sinh terms for stability at small separation.
        chord = 2 * math.sinh((e1-e2)/(2*radius))**2 + 2 * math.cosh(e1/radius)*math.cosh(e2/radius)*math.sinh(dn/(2*radius))**2
        native = 2 * radius * math.asinh(math.sqrt(max(0.0, chord/2)))
        h1 = scale * (z1 - f['height_datum_z'])
        h2 = scale * (z2 - f['height_datum_z'])
        source_3d = scale * math.hypot(x1-x2, y1-y2, z1-z2)
        # Normal lift: cosh(d3/R)-1 = cosh(h1/R)cosh(h2/R)
        # * (cosh(d2/R)-1) + 2sinh²((h1-h2)/(2R)).
        chord_3d = (math.cosh(h1/radius)*math.cosh(h2/radius)*chord +
                    2 * math.sinh((h1-h2)/(2*radius))**2)
        native_3d = 2 * radius * math.asinh(math.sqrt(max(0.0, chord_3d/2)))
        return {'a':a['id'],'b':b['id'],'source_plan_m':planar,'native_h2_m':native,
                'difference_m':native-planar,'relative_error':(native/planar-1) if planar else 0.0,
                'source_xyz_m':source_3d,'native_ambient_h3_m':native_3d,
                'ambient_difference_m':native_3d-source_3d,
                'ambient_relative_error':(native_3d/source_3d-1) if source_3d else 0.0}

    # Exact checks: identity and vertical normal geodesic, plus a reference-axis
    # horizontal geodesic at zero lift, whose length is its north displacement.
    def synthetic(x, y, z): return {'id':'test', 'xyz':[x, y, z]}
    origin = synthetic(f['source_origin_x'], f['source_origin_y'], f['height_datum_z'])
    same = pair(origin, origin)
    vertical = pair(origin, synthetic(f['source_origin_x'], f['source_origin_y'], f['height_datum_z'] + 17/scale))
    axis = pair(origin, synthetic(f['source_origin_x'] + 100/scale, f['source_origin_y'], f['height_datum_z']))
    assert same['native_h2_m'] == 0 and same['native_ambient_h3_m'] == 0
    assert math.isclose(vertical['native_ambient_h3_m'], 17, abs_tol=1e-9)
    assert math.isclose(axis['native_ambient_h3_m'], 100, abs_tol=1e-9)
    pairs = [pair(a, b) for a, b in itertools.combinations(markers, 2)]
    errors = sorted(p['relative_error'] for p in pairs)
    maximum = max(pairs, key=lambda p: p['relative_error'])
    errors_3d = sorted(p['ambient_relative_error'] for p in pairs)
    maximum_3d = max(pairs, key=lambda p: p['ambient_relative_error'])
    named_pairs = {
        'generals': pair(anchors['npc.11948'], anchors['npc.11946']),
        'mines': pair(anchors['site.irondeep-mine'], anchors['site.coldtooth-mine']),
        'north_mine_to_alliance_general': pair(anchors['site.irondeep-mine'], anchors['npc.11948']),
        'south_mine_to_horde_general': pair(anchors['site.coldtooth-mine'], anchors['npc.11946']),
    }
    def north(i): return anchors[i]['xyz'][0]
    def east(i): return -anchors[i]['xyz'][1]
    ordering = {
        'alliance_general_north_of_horde': north('npc.11948') > north('npc.11946'),
        'dun_baldar_north_bunker_north_of_south': north('site.dun-baldar-north-bunker') > north('site.dun-baldar-south-bunker'),
        'east_frostwolf_tower_east_of_west': east('site.east-frostwolf-tower') > east('site.west-frostwolf-tower'),
        'irondeep_north_of_coldtooth': north('site.irondeep-mine') > north('site.coldtooth-mine'),
    }
    receipt = {
        'scope':'Proposed analytic ground-plane and normal-lift embedding of research anchors; not runtime placements, terrain-surface routes, or live movement.',
        'coordinate_roles':'17 client markers, two community reconstructed spawns and two TBC authored WMO pivots; see inventory.',
        'mapping':{'source_unit_to_native_m':scale,**f,'east':'scale * (origin_y - source_y)', 'north':'scale * (source_x - origin_x)', 'height':'scale * (source_z - height_datum_z)'},
        'objective_pair_count':len(pairs),
        'objective_relative_error':{'mean':sum(errors)/len(errors),'p95_nearest_rank':errors[math.ceil(.95*len(errors))-1], 'maximum':maximum},
        'objective_ambient_h3_relative_error':{'mean':sum(errors_3d)/len(errors_3d),'p95_nearest_rank':errors_3d[math.ceil(.95*len(errors_3d))-1], 'maximum':maximum_3d},
        'analytic_self_checks':{'identity_m':same['native_ambient_h3_m'],'vertical_17m':vertical['native_ambient_h3_m'],'reference_axis_100m':axis['native_ambient_h3_m']},
        'named_pairs':named_pairs,'ordering':ordering,'all_ordering_checks_passed':all(ordering.values()),
        'objective_pairs':pairs,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(receipt, indent=2, allow_nan=False)+'\n',encoding='utf-8')
    print(f"{len(pairs)} objective pairs; mean {receipt['objective_relative_error']['mean']:.6%}; max {maximum['relative_error']:.6%}; ordering {all(ordering.values())}")
    print(args.output)
    if not all(ordering.values()) or maximum['relative_error'] > .02:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
