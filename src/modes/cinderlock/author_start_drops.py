"""Apply the editable start-passage controls to this mode's landscape pack.

The archive is not read at build or runtime. This updates only the four
covered-route records; historical facings and other controls are retained.
"""
from pathlib import Path
import hashlib
import importlib.util
import json
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
spec = importlib.util.spec_from_file_location("pack_landscape", ROOT / "tools/pack-landscape.py")
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)
path = HERE / "content/landscape/controls-landform-hpp.lnd"
meta_path = path.with_suffix(".json")
rows = json.loads((HERE / "start_drops.json").read_text())["routes"]
assert [(r["team"], r["gate"]) for r in rows] == [(0,0),(0,1),(1,0),(1,1)]
tables = pack.inspect(path)
target = next(t for t in tables if t["id"] == "cinderlock/controls-landform-hpp/covered_routes")
target["values"] = [[r["entrance"], r["exit"]] for r in rows]
parts = []
payloads = {}
for table in tables:
    key = table["id"].encode()
    scalar, shape, values = table["scalar"], table["shape"], table["values"]
    if scalar:
        fmt = {1:"B", 2:"H", 3:"h", 4:"i", 5:"f", 6:"d"}[scalar]
        payload = struct.pack("<" + str(len(values)) + fmt, *values)
    else:
        payload = json.dumps(values, separators=(",", ":"), allow_nan=False).encode()
    header = struct.pack("<H", len(key)) + key + struct.pack("<BBII", scalar, len(shape)-1, shape[0], len(payload))
    header += b"".join(struct.pack("<I", n) for n in shape[1:])
    parts.append(header + payload)
    payloads[table["id"]] = payload
data = b"CWL1" + struct.pack("<I", len(parts)) + b"".join(parts)
if path.read_bytes() != data:
    path.write_bytes(data)
metadata = json.loads(meta_path.read_text())
metadata["attachment_bytes"] = len(data)
metadata["attachment_sha256"] = hashlib.sha256(data).hexdigest()
metadata["start_drop_authoring"] = "src/modes/cinderlock/start_drops.json; lower-level source ray measurements"
for table in metadata["tables"]:
    payload = payloads[table["id"]]
    table["payload_bytes"] = len(payload)
    table["payload_sha256"] = hashlib.sha256(payload).hexdigest()
text = json.dumps(metadata, indent=2) + "\n"
if meta_path.read_text() != text:
    meta_path.write_text(text)
assert len(pack.inspect(path)) == len(tables)
print("Updated four Cinderlock lower-passage controls; other landscape tables retained.")
