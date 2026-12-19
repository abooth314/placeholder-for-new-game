"""Pack editable source-ray water-bed controls for the two bridge regions.

Only the compact numeric authoring file is used here; build and runtime never
read the research archive or import its source art.
"""
from pathlib import Path
import hashlib
import json
import struct

HERE = Path(__file__).resolve().parent
source = HERE / "bridge_water_beds.json"
document = json.loads(source.read_text())
rows = document["samples"]
assert rows and len({(row[0], row[1]) for row in rows}) == len(rows)
assert all(len(row) == 3 and isinstance(row[0], int) and isinstance(row[1], int)
           and 250. < row[2] < 335. for row in rows)
identifier = "cinderlock/bridge_water_beds/samples"
lattice_id = "cinderlock/bridge_water_beds/lattice"
origin = document["source_origin_xy"]
lattice = [origin[0], origin[1], document["source_step"]]
assert len(origin) == 2 and lattice[2] > 0
payload = json.dumps(rows, separators=(",", ":"), allow_nan=False).encode()
lattice_payload = struct.pack("<3d", *lattice)
def table(name, scalar, count, data):
    key = name.encode()
    return struct.pack("<H", len(key)) + key + struct.pack("<BBII", scalar, 0, count, len(data)) + data
packed = b"CWL1" + struct.pack("<I", 2)
packed += table(identifier, 0, len(rows), payload) + table(lattice_id, 6, 3, lattice_payload)
path = HERE / "content/landscape/bridge_water_beds.lnd"
if not path.exists() or path.read_bytes() != packed:
    path.write_bytes(packed)
metadata = {
    "schema": 1, "source": "src/modes/cinderlock/bridge_water_beds.json",
    "source_bytes": source.stat().st_size, "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
    "attachment_bytes": len(packed), "attachment_sha256": hashlib.sha256(packed).hexdigest(),
    "tables": [{"id": identifier, "element": "BridgeWaterBed", "rows": len(rows), "scalar": 0,
                "payload_bytes": len(payload), "payload_sha256": hashlib.sha256(payload).hexdigest()},
               {"id": lattice_id, "element": "double", "rows": 3, "scalar": 6,
                "payload_bytes": len(lattice_payload), "payload_sha256": hashlib.sha256(lattice_payload).hexdigest()}],
    "coordinates": "Integer water-cell indices and source-space geometric bed elevation; see authoring JSON.",
}
text = json.dumps(metadata, indent=2) + "\n"
meta = path.with_suffix(".json")
if not meta.exists() or meta.read_text() != text:
    meta.write_text(text)
print(f"Packed {len(rows)} bridge-side water-bed samples.")
