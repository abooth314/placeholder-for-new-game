"""Read the mode's shared numeric structure authoring heights."""
import re
import json
import struct
from pathlib import Path
def values():
    text=Path(__file__).with_name('structure_fit.hpp').read_text()
    return {k:float(v) for k,v in re.findall(r'constexpr double (\w+)\s*=\s*([-+.\deE]+);',text)}

def synchronize_rooms():
    """Refresh only room dimensions in the runtime's prepared numeric table.

    Keep all other compiled controls, including physical fitted bearings,
    byte-identical. Native geometry and the authoring scripts share this fit.
    """
    path=Path(__file__).parent/'content/landscape/generated-controls.lnd'
    if not path.exists():return
    data=path.read_bytes();assert data[:4]==b'CWL1'
    count,=struct.unpack_from('<I',data,4);offset=8;entries=[];fit=values()
    for _ in range(count):
        start=offset;length,=struct.unpack_from('<H',data,offset);offset+=2
        key=data[offset:offset+length].decode();offset+=length
        kind,rank,rows,size=struct.unpack_from('<BBII',data,offset);offset+=10
        shape=data[offset:offset+rank*4];offset+=rank*4
        payload=data[offset:offset+size];offset+=size
        if key!='tideglass/authored/buildings':
            entries.append(data[start:offset]);continue
        records=json.loads(payload)
        for row in records:
            prefix={'cottage':'house_a','house_e':'house_e','house_c':'house_c'}.get(row[0])
            if prefix:
                row[6],row[7]=fit[prefix+'_width'],fit[prefix+'_depth']
            if row[0]=='house_c':row[9]=fit['house_c_body_z']
        payload=json.dumps(records,separators=(',',':'),allow_nan=False).encode()
        entries.append(struct.pack('<H',length)+key.encode()+struct.pack('<BBII',kind,rank,rows,len(payload))+shape+payload)
    assert offset==len(data)
    result=b'CWL1'+struct.pack('<I',count)+b''.join(entries)
    if result!=data:path.write_bytes(result)
    metadata=json.loads(path.with_suffix('.json').read_text());metadata['attachment_bytes']=len(result)
    path.with_suffix('.json').write_text(json.dumps(metadata,indent=2)+'\n')
