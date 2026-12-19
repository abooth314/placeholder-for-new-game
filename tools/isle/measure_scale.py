"""Reproduce the absolute-scale survey from numeric client controls only.

The removable archive is optional research input, never a runtime dependency.
Example: python -B tools/isle/measure_scale.py --archive 'D:/Battleground Research/Isle of Conquest'
         --output out/<managed-task>/source-measurements.json
"""
import argparse
import hashlib
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OLD_SCALE = 0.22
METRES_PER_YARD = 0.9144


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    output = args.output.absolute()
    output.relative_to(ROOT / 'out')
    source = args.archive / 'evidence/client/build-12.1.5.70783'
    paths = [source / name for name in ['models.json', 'vehicle-models.json', 'vehicle-joins.json']]
    models, vehicles, joins = [json.loads(path.read_text(encoding='utf-8')) for path in paths]
    workshop = next(row for row in models['models'] if row['file_data_id'] == 116785)
    portal = next(row for row in workshop['portals'] if row['index'] == 1)
    # Width is measured along the bottom edge in the portal's own plane, not
    # the larger axis-aligned bounding box of a tapered/tilted opening.
    points = sorted(portal['points_local'], key=lambda point: point[2])
    a, b = points[:2]
    width = math.dist(a, b)
    height = max(p[2] for p in points) - min(p[2] for p in points)
    keep_distance = math.hypot(1255.5 - 320., -763.4 + 831.929)
    hq_distance = math.hypot(1319.38932 - 255.05339, -765.0306 + 831.92904)
    body_rows = []
    for row in vehicles['models']:
        if row['file_data_id'] not in [123367, 125882]:
            continue
        body_rows.append({'id': row['file_data_id'], 'name': row['title'],
                          'raw_static_mesh_size_source_units': row['static_mesh_size_xyz_local'],
                          'raw_static_mesh_size_m': [n * METRES_PER_YARD for n in row['static_mesh_size_xyz_local']],
                          'qualification': 'Static mesh only; display scale, creature scale, animation and collision are separate. Native prototype vehicle dimensions are not silently replaced.'})
    measurements = {
        'build': models['build'], 'map_id': 628,
        'calibration': {'game_distance_unit': 'yard', 'metres_per_source_unit': METRES_PER_YARD,
                        'previous_metres_per_source_unit': OLD_SCALE,
                        'linear_enlargement': METRES_PER_YARD / OLD_SCALE,
                        'area_enlargement': (METRES_PER_YARD / OLD_SCALE) ** 2,
                        'qualification': 'Yard-calibrated target for this native reconstruction; not a live WoW stopwatch measurement.'},
        'controls': {'keep_centre_spacing_source_units': keep_distance,
                     'keep_centre_spacing_previous_m': keep_distance * OLD_SCALE,
                     'keep_centre_spacing_target_m': keep_distance * METRES_PER_YARD,
                     'headquarters_origin_spacing_source_units': hq_distance,
                     'headquarters_origin_spacing_target_m': hq_distance * METRES_PER_YARD,
                     'ui_map_rectangle_source_units': [2650., 1766.66658401487],
                     'ui_map_rectangle_m': [2650. * METRES_PER_YARD, 1766.66658401487 * METRES_PER_YARD],
                     'ui_map_qualification': 'UI assignment includes water and background; it does not define a playable rectangle.'},
        'workshop': {'file_data_id': 116785, 'placement_id': 4307346,
                     'full_mesh_envelope_source_units': workshop['size_xyz_local'],
                     'full_mesh_envelope_m': [n * METRES_PER_YARD for n in workshop['size_xyz_local']],
                     'assembly_portal_points_source': portal['points_local'],
                     'assembly_portal_bottom_edge_source_units': width,
                     'assembly_portal_bottom_edge_m': width * METRES_PER_YARD,
                     'assembly_portal_vertical_span_m': height * METRES_PER_YARD,
                     'qualification': 'Visibility aperture provides a numeric fitting control, not proof of collision. The native test drives the actual produced engine through the procedural bay.'},
        'vehicle_mesh_controls': body_rows,
        'historical_workshop_spawn_source': {'siege_engine': [773.680542, -884.092041, 16.8090363],
            'source': 'https://335.trinitycore.net/d0/d91/battlegroundic_8h_source',
            'qualification': 'Historical server implementation; not asserted to be current Retail server state.'},
        'inputs': [{'name': path.name, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()} for path in paths],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(measurements, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'output': str(output), 'linear_enlargement': METRES_PER_YARD / OLD_SCALE,
                      'keep_centres_target_m': keep_distance * METRES_PER_YARD,
                      'assembly_portal_width_m': width * METRES_PER_YARD}))


if __name__ == '__main__':
    main()
