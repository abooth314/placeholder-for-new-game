"""Author and inspect version 1 native landscape attachments.

Numeric values are stored little endian with their authored scalar precision.
Small heterogeneous records use bounded JSON, never C++ or imported mesh data.
The migration command replaces generated numeric includes with typed bindings;
the original author/export recipes and source inventories remain authoritative.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
SCALARS = {'std::uint8_t': (1, 'B'), 'std::uint16_t': (2, 'H'),
           'std::int16_t': (3, 'h'), 'int': (4, 'i'), 'std::int32_t': (4, 'i'),
           'float': (5, 'f'), 'double': (6, 'd')}
ENUMS = {f'TerrainSurfaceAxis::{v}': i for i, v in enumerate(['Height', 'East', 'North'])}
ENUMS.update({f'TerrainSurfaceFinish::{v}': i for i, v in enumerate(['Soil', 'Rock', 'Lava', 'Ore'])})
ENUMS.update({f'SceneryKind::{v}': i for i, v in enumerate(['Tree', 'Plant', 'Weed', 'Float', 'Prop'])})
TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|(?:[A-Za-z_]\w*::)*[A-Za-z_]\w*(?:\s*<[^{};]*>)?|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?[fFuUlL]*|[{},]')

def split_template(s):
    parts, start, depth = [], 0, 0
    for i, c in enumerate(s):
        if c == '<': depth += 1
        elif c == '>': depth -= 1
        elif c == ',' and depth == 0: parts.append(s[start:i].strip()); start = i + 1
    parts.append(s[start:].strip())
    return parts

def clean_source(s):
    return re.sub(r'//[^\n]*|/\*.*?\*/', '', s, flags=re.S)

def parse_values(s):
    source = clean_source(s)
    matches = list(TOKEN.finditer(source))
    cursor = 0
    for match in matches:
        if source[cursor:match.start()].strip(): raise ValueError('nonliteral initializer expression')
        cursor = match.end()
    if source[cursor:].strip(): raise ValueError('trailing nonliteral initializer expression')
    tokens = [match.group() for match in matches]
    index = 0
    def value():
        nonlocal index
        token = tokens[index]; index += 1
        if index < len(tokens) and tokens[index] == '{' and token != '{':
            return value()  # native aggregate type prefix
        if token == '{':
            result = []
            while tokens[index] != '}':
                if tokens[index] == ',': index += 1; continue
                result.append(value())
            index += 1
            return result
        if token.startswith('"'): return json.loads(token)
        if token in ENUMS: return ENUMS[token]
        if token in ('true', 'false'): return token == 'true'
        if re.fullmatch(r'[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?[fFuUlL]*', token):
            suffix = re.search(r'[fFuUlL]+$', token)
            raw = token[:suffix.start()] if suffix else token
            number = float(raw) if '.' in raw or 'e' in raw.lower() else int(raw)
            if suffix and 'f' in suffix.group().lower(): number = struct.unpack('<f', struct.pack('<f', number))[0]
            return number
        raise ValueError(f'nonliteral initializer token {token!r}')
    result = value()
    if index != len(tokens): raise ValueError(f'trailing tokens {tokens[index:index+5]}')
    return result

def normalize(v):
    if isinstance(v, list):
        while len(v) == 1 and isinstance(v[0], list): v = v[0]
        return [normalize(x) for x in v]
    return v

def table_values(body, declaration_type=''):
    values = parse_values(body)
    if declaration_type.startswith('std::array<') and len(values) == 1 and isinstance(values[0], list):
        parts = split_template(declaration_type[len('std::array<'):-1])
        count = int(parts[1]) if len(parts)>1 and parts[1].isdigit() else None
        if count != len(values): values = values[0]
    return [normalize(value) for value in values]

def dimensions(v):
    if not isinstance(v, list): return []
    child = dimensions(v[0])
    if any(dimensions(x) != child for x in v): raise ValueError('nonrectangular scalar table')
    return [len(v)] + child

def flat(v):
    if isinstance(v, list):
        for x in v: yield from flat(x)
    else: yield v

def entry_bytes(key, element, values):
    numeric = element
    while numeric.startswith('std::array<'):
        numeric = split_template(numeric[len('std::array<'):-1])[0]
    if numeric in SCALARS:
        code, fmt = SCALARS[numeric]
        shape = dimensions(values)
        sequence = list(flat(values))
        payload = struct.pack('<' + str(len(sequence)) + fmt, *sequence)
        rank, rows = len(shape) - 1, shape[0]
        sizes = shape[1:]
    else:
        code, rank, rows, sizes = 0, 0, len(values), []
        payload = json.dumps(values, separators=(',', ':'), ensure_ascii=True, allow_nan=False).encode()
    encoded = key.encode()
    header = struct.pack('<H', len(encoded)) + encoded + struct.pack('<BBII', code, rank, rows, len(payload))
    header += b''.join(struct.pack('<I', size) for size in sizes)
    return header + payload, {'id': key, 'element': element, 'rows': rows, 'scalar': code,
                              'payload_bytes': len(payload), 'payload_sha256': hashlib.sha256(payload).hexdigest()}

RAW = {
 'gulch/tree_placements.inc': ('ReferenceTree', 'layout', 'trees.cpp'),
 'gulch/scenery_placements.inc': ('Record', 'records', 'surveyed_scenery.cpp'),
 'kilnwater/structure_placements.inc': ('StructureSite', 'surveyed_structures', 'landform.cpp'),
 'kilnwater/prop_placements.inc': ('SceneProp', 'scenery', 'battlefield.cpp'),
 'kilnwater/furnishing_placements.inc': ('Furnishing', 'furniture', 'battlefield.cpp'),
 'stormglass/reference_placements.inc': ('ReferencePlacement', 'references', 'battlefield.cpp'),
 'stormglass/prop_profiles.inc': ('Profile', 'profiles', 'reference_props.cpp'),
 'tideglass/reference_placements.inc': ('ReferencePlacement', 'references', 'battlefield.cpp'),
 'tideglass/furnishings.inc': ('Furnishing', 'floor_furniture', 'battlefield.cpp'),
 'tideglass/ship_furnishings.inc': ('Furnishing', 'ship_furniture', 'battlefield.cpp'),
}

DECL = re.compile(r'(?P<prefix>(?:(?:inline|static)\s+)*(?:constexpr|const)\s+)'
                  r'(?P<type>std::array(?:\s*<[^;{]*>)?|(?:[A-Za-z_]\w*::)*[A-Za-z_]\w*)\s+'
                  r'(?P<name>\w+)(?P<dims>(?:\s*\[[^\]]*\])*)\s*(?:=\s*)?\{')

def declarations(text):
    for match in DECL.finditer(text):
        start = match.end() - 1; depth = 0
        quote = False; escaped = False
        for i in range(start, len(text)):
            c = text[i]
            if quote:
                if escaped: escaped = False
                elif c == '\\': escaped = True
                elif c == '"': quote = False
                continue
            if c == '"': quote = True
            elif c == '{': depth += 1
            elif c == '}':
                depth -= 1
                if not depth:
                    end = i + 1
                    while end < len(text) and text[end].isspace(): end += 1
                    if text[end:end+1] == ';': yield match, start, end + 1
                    break

def convert_file(path, archive_path, backup):
    text = path.read_text(encoding='utf-8-sig')
    if 'LandscapeTable<' in text and path.relative_to(ROOT/'src/modes').as_posix() in RAW: return None
    relative = path.relative_to(ROOT/'src/modes').as_posix()
    mode = relative.split('/')[0]
    stem = path.stem
    entries, changes, skipped = [], [], []
    if relative in RAW:
        element, name, owner = RAW[relative]
        value = table_values('{' + text + '}')
        key = f'{mode}/{stem}/{name}'
        data, meta = entry_bytes(key, element, value); entries.append((data, meta))
        changes.append((0, len(text), f'// Pack-owned numeric authoring data. See landscape/{stem}.json.\nconst LandscapeTable<{element},{len(value)}> {name}{{"{key}"}};\n'))
        owner_path = path.parent / owner
        source = owner_path.read_text()
        if stem == 'ship_furnishings':
            pass  # The owning function includes both independent tables.
        else:
            owner_name = 'furniture' if stem == 'furnishings' and mode == 'tideglass' else name
            pattern = re.compile(r'(?:constexpr|const)\s+' + re.escape(element) + r'\s+' + re.escape(owner_name) + r'\s*\[\]\s*(?:=\s*)?\{\s*#include\s+"[^"]*' + re.escape(path.name) + r'"\s*(?:#include\s+"ship_furnishings.inc"\s*)?\};')
            replacement = '#include "' + path.name + '"'
            if stem == 'furnishings' and mode == 'tideglass':
                replacement += '\n#include "ship_furnishings.inc"\n    const auto &furniture = landscape_cached("tideglass/furniture", [&] { std::vector<Furnishing> all(floor_furniture.begin(),floor_furniture.end()); all.insert(all.end(),ship_furniture.begin(),ship_furniture.end()); return all; });'
            source, count = pattern.subn(lambda _: replacement, source)
            if not count and not re.search(r'#include\s+"[^"]*'+re.escape(path.name)+r'"',source): raise ValueError(f'missing raw include wrapper in {owner_path}')
            owner_path.write_text(source)
    else:
        for match, start, end in declarations(text):
            element = match['type'].strip()
            body = text[start:end-1].rstrip().removesuffix(';').rstrip()
            dims = re.findall(r'\[([^\]]*)\]', match['dims'])
            name = match['name']
            if element == 'std::array':
                first = re.match(r'\{\s*([\w:]+(?:\s*<[^{}]*>)?)\s*\{', clean_source(body))
                if not first:
                    try: sample = table_values(body)[0]
                    except (ValueError,IndexError): skipped.append(name); continue
                    element = 'const char *' if isinstance(sample,str) else 'double' if isinstance(sample,float) else 'int'
                else: element = first.group(1)
                if element == 'std::array':
                    sample = normalize(parse_values(body))[0]
                    scalar = 'double' if any(isinstance(x, float) for x in sample) else 'int'
                    element = f'std::array<{scalar},{len(sample)}>'
            elif element.startswith('std::array<'):
                element = split_template(element[len('std::array<'):-1])[0]
            elif dims:
                for d in reversed(dims[1:]): element = f'std::array<{element},{d}>'
            else:
                skipped.append(name); continue
            try: values = table_values(body, match['type'].strip())
            except ValueError as exc:
                skipped.append(f'{name}: {exc}')
                if name in ('district_areas','camp_areas','painted_roads'):
                    changes.append((match.start(),end,f'const LandscapeComposition {name}{{"{mode}/{name}", [] {{ return {match["type"]}{body}; }}}};'))
                elif name == 'roads' and element == 'Road':
                    changes.append((match.start(),end,f'const auto roads=authored_landscape_table("{mode}/authored/roads", [] {{ return std::array{body}; }});'))
                continue
            if not isinstance(values, list) or not values: skipped.append(name); continue
            key = f'{mode}/{stem}/{name}'
            data, meta = entry_bytes(key, element, values); entries.append((data, meta))
            prefix = 'inline ' if 'inline' in match['prefix'] else ''
            changes.append((match.start(), end, f'{prefix}const LandscapeTable<{element},{len(values)}> {name}{{"{key}"}};'))
    if not entries: return None
    backup.parent.mkdir(parents=True, exist_ok=True)
    if not backup.exists(): backup.write_text(text)
    out = text
    for a, b, replacement in reversed(changes): out = out[:a] + replacement + out[b:]
    if path.suffix == '.hpp':
        out = out.replace('#include <array>', '#include <array>\n#include "world/landscape_data.hpp"')
    path.write_text(out)
    archive_path.parent.mkdir(parents=True, exist_ok=True)
    previous_meta = json.loads(archive_path.with_suffix('.json').read_text()) if archive_path.with_suffix('.json').exists() else {}
    if archive_path.exists() and previous_meta.get('tables'):
        replaced = {item[1]['id'] for item in entries}
        for old,meta in zip(inspect(archive_path),previous_meta['tables']):
            if old['id'] in replaced: continue
            code=old['scalar'];shape=old['shape'];values=old['values']
            if code:
                fmt={1:'B',2:'H',3:'h',4:'i',5:'f',6:'d'}[code]
                data=struct.pack('<'+str(len(values))+fmt,*values)
            else: data=json.dumps(values,separators=(',',':'),ensure_ascii=True,allow_nan=False).encode()
            key=old['id'].encode();header=struct.pack('<H',len(key))+key+struct.pack('<BBII',code,len(shape)-1,shape[0],len(data))
            header+=b''.join(struct.pack('<I',n) for n in shape[1:])
            entries.append((header+data,meta))
    entries.sort(key=lambda item:item[1]['id'])
    payload = b'CWL1' + struct.pack('<I', len(entries)) + b''.join(x[0] for x in entries)
    if not archive_path.exists() or archive_path.read_bytes()!=payload: archive_path.write_bytes(payload)
    receipt = {'schema': 1, 'source': path.relative_to(ROOT).as_posix(), 'source_bytes': len(text.encode()),
               'source_sha256': hashlib.sha256(text.encode()).hexdigest(), 'attachment_bytes': len(payload),
               'attachment_sha256': hashlib.sha256(payload).hexdigest(), 'tables': [x[1] for x in entries],
               'native_expressions_retained': skipped,
               'coordinates': 'Original Fermi axes, units, scalar precision and ordering preserved. See owning provenance.'}
    if previous_meta.get('source_annotations'): receipt['source_annotations']=previous_meta['source_annotations']
    if previous_meta.get('source_sha256'): receipt['previous_source_sha256']=previous_meta['source_sha256']
    archive_path.with_suffix('.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return receipt

def inspect(path):
    data = path.read_bytes(); pos = 0
    def take(n):
        nonlocal pos
        if n > len(data) - pos: raise ValueError('truncated attachment')
        v = data[pos:pos+n]; pos += n; return v
    if take(4) != b'CWL1': raise ValueError('unsupported version')
    count, = struct.unpack('<I', take(4)); result = []
    for _ in range(count):
        name_size, = struct.unpack('<H', take(2)); key = take(name_size).decode()
        kind, rank, rows, size = struct.unpack('<BBII', take(10))
        shape = [rows] + [struct.unpack('<I', take(4))[0] for _ in range(rank)]
        payload = take(size)
        if kind:
            fmt = {1:'B',2:'H',3:'h',4:'i',5:'f',6:'d'}[kind]
            width = struct.calcsize(fmt)
            if size != __import__('math').prod(shape) * width: raise ValueError('scalar payload size mismatch')
            values = [x[0] for x in struct.iter_unpack('<'+fmt, payload)]
        else:
            values = json.loads(payload)
            if len(values) != rows: raise ValueError('record shape mismatch')
        result.append({'id': key, 'scalar': kind, 'shape': shape, 'values': values,
                       'payload_sha256': hashlib.sha256(payload).hexdigest()})
    if pos != len(data): raise ValueError('trailing bytes')
    return result

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--inspect', type=Path)
    parser.add_argument('--json', type=Path, help='unpack an attachment into editable JSON')
    parser.add_argument('--pack', type=Path, help='pack editable schema-1 table JSON')
    parser.add_argument('--output', type=Path, help='destination for --pack')
    parser.add_argument('--migrate', action='store_true')
    parser.add_argument('--verify', action='store_true')
    args = parser.parse_args()
    if args.pack:
        if not args.output: parser.error('--pack requires --output')
        document = json.loads(args.pack.read_text())
        if document.get('schema') != 1: raise ValueError('unsupported authoring schema')
        entries = []
        for table in document['tables']:
            key = table['id'].encode(); kind = table['scalar']; shape = table['shape']; values = table['values']
            if not shape or not 0 <= kind <= 6: raise ValueError('invalid authoring table shape/type')
            if kind:
                fmt = {1:'B',2:'H',3:'h',4:'i',5:'f',6:'d'}[kind]
                if len(values) != __import__('math').prod(shape): raise ValueError('scalar count does not match shape')
                payload = struct.pack('<'+str(len(values))+fmt,*values)
            else:
                if len(shape) != 1 or len(values) != shape[0]: raise ValueError('record row count does not match shape')
                payload = json.dumps(values,separators=(',',':'),allow_nan=False).encode()
            header = struct.pack('<H',len(key))+key+struct.pack('<BBII',kind,len(shape)-1,shape[0],len(payload))
            header += b''.join(struct.pack('<I',n) for n in shape[1:])
            entries.append(header+payload)
        data = b'CWL1'+struct.pack('<I',len(entries))+b''.join(entries)
        if len(data)>32*1024*1024: raise ValueError('attachment exceeds native 32 MiB bound')
        args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_bytes(data)
        inspect(args.output)
        print(f'Packed {len(entries)} native tables into {len(data)} bytes')
    if args.inspect:
        values = inspect(args.inspect)
        if args.json: args.json.write_text(json.dumps({'schema':1,'tables':values}, indent=2)+'\n')
        print(json.dumps([{k:v for k,v in x.items() if k!='values'} for x in values], indent=2))
    if args.migrate:
        inventory_path = ROOT/'out/content-migration-20261118/landscape/numeric-inventory.json'
        existing = json.loads(inventory_path.read_text()).get('sources',[]) if inventory_path.exists() else []
        receipts = []
        paths = sorted((ROOT/'src/modes').glob('*/*.inc'))
        paths += sorted((ROOT/'src/modes/saltwake').glob('*survey.hpp'))
        for path in paths:
            if path.name == 'fidelity_terrain_probes.inc': continue  # diagnostic-only observations
            mode = path.parent.name
            pack = ROOT/'assets'/mode if mode in ('gulch','valley') else path.parent/'content'
            receipt = convert_file(path, pack/'landscape'/(path.stem+'.lnd'), ROOT/'out/manual-delete/content-landscape-20261118/compiled-tables'/mode/path.name)
            if receipt: receipts.append(receipt)
        for mode in sorted({r['source'].split('/')[2] for r in receipts}):
            pack = ROOT/'assets'/mode if mode in ('gulch','valley') else ROOT/'src/modes'/mode/'content'
            module = pack/'modules/landscape.json'; module.parent.mkdir(parents=True, exist_ok=True)
            document = json.loads(module.read_text()) if module.exists() else {'schema':1,'attachments':[]}
            for r in receipts:
                relative = f'landscape/{Path(r["source"]).stem}.lnd'
                if r['source'].split('/')[2]==mode and relative not in document['attachments']: document['attachments'].append(relative)
            module.write_text(json.dumps(document,indent=2)+'\n')
        output = ROOT/'out/content-migration-20261118/landscape'; output.mkdir(parents=True, exist_ok=True)
        by_source = {r['source']:r for r in existing}
        by_source.update({r['source']:r for r in receipts})
        (output/'numeric-inventory.json').write_text(json.dumps({'schema':1,'sources':list(by_source.values())},indent=2)+'\n')
        print(f'Migrated {len(receipts)} numeric sources, {sum(len(x["tables"]) for x in receipts)} tables')
    if args.verify:
        checked = 0
        for root in [ROOT/'assets', ROOT/'src/modes']:
            for path in root.rglob('*.lnd'):
                meta = json.loads(path.with_suffix('.json').read_text())
                tables = inspect(path)
                if meta.get('native_generated'):
                    if path.stat().st_size != meta['attachment_bytes']: raise ValueError(f'generated attachment size mismatch {path}')
                    if [(x['id'],x['shape'][0]) for x in tables] != [(x['id'],x['rows']) for x in meta['tables']]: raise ValueError(f'generated table shape mismatch {path}')
                else:
                    if hashlib.sha256(path.read_bytes()).hexdigest() != meta['attachment_sha256']: raise ValueError(f'attachment hash mismatch {path}')
                    if [x['payload_sha256'] for x in tables] != [x['payload_sha256'] for x in meta['tables']]: raise ValueError(f'table hash mismatch {path}')
                checked += len(tables)
        print(f'PASS: {checked} native tables: measured payload hashes and generated shapes verified')

if __name__ == '__main__': main()
