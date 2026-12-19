"""Field wire format in native Weights order. Linear layers store rows then biases."""
ROLES = (0, 1, 2, 3, 5, 6)
MAGIC = b"AHFIELD1"
VERSION = 26
BASE = 57453
# Input, hidden, hidden, output. Native order precedes recurrent state.
SHAPES = {
    "rank": (32, 64, 48, 2),
    "track": (12, 64, 48, 2),
    "plan": (36, 48, 32, 3),
    "travel": (32, 64, 48, 25),
    "fight": (48, 128, 96, 23),
    "scan": (12, 32, 16, 4),
    "probe": (20, 48, 32, 6),
    "skill": (64, 64, 48, 15),
}


def head_slice(name):
    """An exact range of float indices, excluding the 32-byte wire header."""
    offset = 0
    for layer, shape in SHAPES.items():
        size = sum((a+1)*b for a,b in zip(shape,shape[1:]))
        if layer == name:
            return slice(offset,offset+size)
        offset += size
    raise ValueError(f"Unknown fitted head {name}")


EXTRA = {
    "priority": (32,1), "response": (64,25), "maneuver": (64,25),
    "coordination": (24,2), "tactics": (32,1), "utility": (16,11),
    "pursuit": (32,25), "navigation": (32,25), "trajectory": (24,2), "strategy": (24,1),
    "adaptation": (32,25), "survey": (16,2), "formation": (64,2), "posture": (32,25),
    "opportunity": (32,1), "commitment": (32,1),
    "exchange": (192,25),
    "relay": (32,4),
    "escort": (32,3),
    "departure": (32,8),
    "dispatch": (64,4),
    "consult": (16,1),
    "balance": (48,4),
    "detour": (48,8),
    "footing": (40,9),
    "recovery": (40,2),
    "patrol": (56,3),
    "stabilize": (32,2),
    "release": (64,2),
    # Two small SiLU networks. The three matrices of each follow native
    # Head order. Earlier linears retain every offset, including release.
    "attention_in": (48,64), "attention_hidden": (64,40), "aperture": (40,10),
    "retention_in": (24,32), "retention_hidden": (32,16), "evict": (16,1),
    "bearing_in": (32,48), "bearing_hidden": (48,32), "orientation": (32,9),
    "support_in": (40,64), "support_hidden": (64,40), "rendezvous": (40,3),
    "incantation": (16,2),
}
OFFSETS = {}
EXTRAS = 0
for name, (inputs, outputs) in EXTRA.items():
    OFFSETS[name] = EXTRAS
    EXTRAS += (inputs + 1) * outputs


def digest(payload):
    """The native payload integrity tag. Use SHA-256 over the full file for identity."""
    h = 14695981039346656037
    for v in payload:
        h = ((h ^ v) * 1099511628211) & 0xffffffffffffffff
    return h
