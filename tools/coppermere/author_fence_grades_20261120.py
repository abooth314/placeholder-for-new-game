"""Make terrain-following procedural rail variants from the base recipes."""
import argparse
import copy
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONTENT = ROOT/'src/modes/coppermere/content'


def graded(base, step):
    slope = step/8
    visual = copy.deepcopy(base)
    visual['id'] += ('_up' if step > 0 else '_down') + str(abs(step))
    result = []
    for part in visual['parts']:
        p = copy.deepcopy(part)
        # Long horizontal boards, rails and foundations follow the sampled
        # slope. Separate short boxes approximate their solid collision.
        if p['primitive'] == 'box' and p['size'][0] > 1:
            if p.get('solid'):
                for section in range(3):
                    collider = copy.deepcopy(p)
                    width = p['size'][0]/3
                    x = p['center'][0] - p['size'][0]/2 + (section+.5)*width
                    collider['center'][0] = x
                    collider['center'][1] += slope*x
                    collider['size'][0] = width+.04
                    collider['size'][1] += abs(slope)*width
                    collider['collision_only'] = True
                    result.append(collider)
                p['solid'] = False
            p['rise_x'] = [slope, slope]
        else:
            p['center'][1] += slope*p['center'][0]
            for endpoint in ('end', 'tip'):
                if endpoint in p:
                    p[endpoint][1] += slope*p[endpoint][0]
        result.append(p)
    visual['parts'] = result
    return visual


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--destination', type=Path, default=CONTENT/'fence-grades.json')
    args = parser.parse_args()
    base = json.loads((CONTENT/'landmarks.json').read_text(encoding='utf-8'))
    names = {'coppermere:farm_fence', 'coppermere:camp_rail', 'coppermere:company_rail'}
    recipes = [v for v in base['visuals'] if v['id'] in names]
    assert len(recipes) == len(names)
    result = {'schema': 1, 'visuals': [graded(v, step) for v in recipes
                                       for step in range(-8, 9) if step]}
    args.destination.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')


if __name__ == '__main__':
    main()
