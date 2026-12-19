"""Fit editable vehicle widths to pinned numeric client envelopes/display scales."""
import argparse
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VEHICLES = {'lobber': 34775, 'ram': 34776, 'spring': 34793, 'slinger': 34802, 'engine_turret': 34777}


def width(recipe):
    low, high = float('inf'), -float('inf')
    for part in recipe['parts']:
        x, size, kind = part['center'][0], part.get('size', [.01] * 3), part['primitive']
        if kind in ('cone', 'ellipsoid', 'canopy', 'gourd', 'beacon'):
            a, b = x - size[0], x + size[0]
        elif kind in ('beam', 'leaf'):
            a, b = min(x, part['end'][0]) - size[0], max(x, part['end'][0]) + size[0]
        elif kind == 'triangle':
            a, b = min(x, part['end'][0], part['tip'][0]), max(x, part['end'][0], part['tip'][0])
        else:
            a, b = x - size[0] * .5, x + size[0] * .5
        low, high = min(low, a), max(high, b)
    return high - low


def scale(recipe, factor):
    for part in recipe['parts']:
        for key in ('center', 'size', 'end', 'tip'):
            if key in part:
                part[key] = [n * factor for n in part[key]]
    for kind in ('surfaces', 'interiors'):
        for row in recipe.get(kind, []):
            for key in ('center', 'size'):
                row[key] = [n * factor for n in row[key]]
    if 'route_points' in recipe:
        recipe['route_points'] = [[n * factor for n in p] for p in recipe['route_points']]
    for light in recipe.get('lights', []):
        light['center'] = [n * factor for n in light['center']]
        light['radius'] *= factor


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--apply', action='store_true')
    args = parser.parse_args()
    args.output.absolute().relative_to(ROOT / 'out')
    source = args.archive / 'evidence/client/build-12.1.5.70783'
    models = {m['file_data_id']: m for m in json.loads((source / 'vehicle-models.json').read_text())['models']}
    joins = {r['npc_id']: r for r in json.loads((source / 'vehicle-joins.json').read_text())['vehicles']}
    pack = ROOT / 'src/modes/saltwake/content'
    documents = {p: json.loads(p.read_text(encoding='utf-8')) for p in pack.rglob('*.json')}
    recipes = {r['id']: (p, r) for p, d in documents.items() for r in d.get('visuals', [])}
    units = {u['id']: u for d in documents.values() for u in d.get('units', [])}
    changed, rows = set(), []
    for name, npc in VEHICLES.items():
        key = 'saltwake:' + name
        path, recipe = recipes[key]
        join = joins[npc]
        model = models[join['model_file_data_id']]
        target = model['static_mesh_size_xyz_local'][1] * join['display_scale'] * join.get('display_override_scale', 1.) * .9144
        previous = width(recipe)
        factor = target / previous
        body_radius = max(.2, float(join['model_record']['CollisionWidth']) * join['display_scale'] * .9144 * .5)
        rows.append({'asset': key, 'npc': npc, 'model_file_data_id': model['file_data_id'],
                     'display_scale': join['display_scale'], 'previous_native_width_m': previous,
                     'target_native_width_m': target, 'applied_factor': factor,
                     'previous_body_radius_m': units[key]['radius'], 'body_radius_m': body_radius,
                     'body_source': 'Half of client CreatureModelData CollisionWidth, including display scale; native capsule approximation.'})
        if args.apply and abs(factor - 1.) > 1e-6:
            scale(recipe, factor)
            changed.add(path)
        if args.apply and abs(units[key]['radius']-body_radius)>1e-8:
            units[key]['radius']=body_radius
            changed.add(pack / 'landscape/arsenal.json')
    if args.apply and changed:
        changed.add(pack / 'landscape/arsenal.json')
        for path in changed:
            path.write_text(json.dumps(documents[path], indent=2) + '\n', encoding='utf-8')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps({'source_build': '12.1.5.70783', 'metres_per_source_unit': .9144,
        'rows': rows, 'applied': args.apply,
        'qualification': 'Uniform width fits of native procedural recipes; original shapes, animation and exact collision meshes are not imported. Native body capsules scale with the fitted art. Movement speed, health and damage remain prototype rules.'}, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(rows, indent=2))


if __name__ == '__main__':
    main()
