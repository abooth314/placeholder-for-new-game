"""Move the one Farm shed clear of the fitted farmhouse window.

Preserves all other survey-derived detail placements and updates the native
attachment's integrity metadata. The authored source point stays recorded.
"""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct

ROOT=Path(__file__).resolve().parents[2]
ATTACHMENT=ROOT/'src/modes/coppermere/content/landscape/detail_placements.lnd'
META=ATTACHMENT.with_suffix('.json')
spec=importlib.util.spec_from_file_location('pack_landscape', ROOT/'tools/pack-landscape.py')
pack=importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)
tables=pack.inspect(ATTACHMENT)
assert len(tables)==1 and tables[0]['id']=='coppermere/detail_placements/details'
rows=tables[0]['values']
target=[r for r in rows if r[0]=='field_shed' and abs(r[2][0]-157.063)<.001
        and abs(r[2][1]+144.491)<.001]
assert len(target)==1, 'Expected the original Farm shed once; no files were changed.'
target[0][2][0]=161.563
entry,entry_meta=pack.entry_bytes(tables[0]['id'],'Detail',rows)
payload=b'CWL1'+struct.pack('<I',1)+entry
meta=json.loads(META.read_text(encoding='utf-8'))
meta['attachment_bytes']=len(payload)
meta['attachment_sha256']=hashlib.sha256(payload).hexdigest()
meta['tables'][0].update(payload_bytes=entry_meta['payload_bytes'],
                         payload_sha256=entry_meta['payload_sha256'])
meta['coordinates']='Survey-fitted Fermi coordinates with the explicit Farm shed clearance adaptation below.'
meta['adaptations_20261120']=[dict(visual='field_shed',source_east_north=[157.063,-144.491],
    native_east_north=[161.563,-144.491],reason='Moved 4.5 authoring-chart metres east to clear the fitted farmhouse wall and window; other placements remain unchanged.')]
ATTACHMENT.write_bytes(payload)
META.write_text(json.dumps(meta,indent=2)+'\n',encoding='utf-8')
print('Refitted Farm shed; all other detail rows retained.')
