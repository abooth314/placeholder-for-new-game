"""Deterministic five-simplex count search; proposals never imply performance."""
from fractions import Fraction
from itertools import combinations
try: from .common import require, object_hash
except ImportError: from common import require, object_hash

ORDER = ("radial-tanh", "split-silu", "crelu", "cardioid", "linear")
DENSE1 = [48, 592, 0, 128, 0]
WIDTHS = {"D1": 768, "D2": 512, "D3": 512, "D4": 384}
GRAPHS = {"d1-l1-d4": ("D1", "D4"), "d1-l1-d2-l2-d4": ("D1", "D2", "D4"),
          "d1-l1-d2-l2-d3-l3-d4": ("D1", "D2", "D3", "D4")}

def checked(values, width):
    require(isinstance(values, (list, tuple)) and len(values) == 5 and
            all(type(n) is int and n >= 0 for n in values) and sum(values) == width, "Invalid integer simplex allocation")
    return tuple(values)

def apportion(quotas, width):
    quotas = [Fraction(value) for value in quotas]
    require(len(quotas) == 5 and min(quotas) >= 0 and sum(quotas) == width, "Invalid exact quotas")
    values = [q.numerator // q.denominator for q in quotas]
    residual = width - sum(values)
    order = sorted(range(5), key=lambda i: (-(quotas[i] - values[i]), i))
    for i in order[:residual]: values[i] += 1
    return checked(values, width)

def blend(left, right, fraction, width):
    left, right = checked(left, width), checked(right, width)
    t = Fraction(fraction)
    require(0 <= t <= 1, "Interpolation must stay inside the simplex")
    return apportion([(1 - t) * a + t * b for a, b in zip(left, right)], width)

def coarse(width, *, include_scaled_prior=False):
    """Pure/pair/historical anchors; optionally add a transferred-mix hypothesis."""
    pure = [tuple(width if i == j else 0 for i in range(5)) for j in range(5)]
    output = list(pure)
    output.append(apportion([Fraction(width * w, 8) for w in (2, 2, 2, 1, 1)], width))
    output += [blend(pure[a], pure[b], Fraction(1, 2), width) for a, b in combinations(range(5), 2)]
    if include_scaled_prior:
        require(width == 384, "Scaled Dense1 hypothesis is defined for Dense4 width384 only")
        output.append(tuple(n // 2 for n in DENSE1))
    return list(dict.fromkeys(output))

def resolution_steps(width):
    require(width in (384, 512), "Qualified later Dense widths are384/512")
    # Final coarse resolution matches the prior12/768 first-Dense fraction.
    return [width // divisor for divisor in (4, 8, 16, 32, 64)]

def candidate_id(graph, dense_counts, *, allow_dense1=False):
    require(graph in GRAPHS and set(dense_counts) == set(GRAPHS[graph]), "Dense graph/count names differ")
    require(allow_dense1 or list(dense_counts["D1"]) == DENSE1, "Dense1 composition is fixed outside an explicit joint treatment")
    layout = {name: list(checked(dense_counts[name], WIDTHS[name])) for name in GRAPHS[graph]}
    return "growth-" + object_hash({"graph": graph, "counts": layout})[:20]

def propose(graph, fixed, varying_layers, ranked_anchors, *, steps, budget, prior=(), allow_dense1=False):
    require(type(budget) is int and 0 <= budget <= 64, "Explicit bounded candidate budget required")
    require(varying_layers and all((name != "D1" or allow_dense1) and name in GRAPHS[graph] for name in varying_layers), "Invalid variable Dense layer")
    seen = {candidate_id(graph, item, allow_dense1=allow_dense1) for item in prior}
    output = []
    def add(counts, origin):
        key = candidate_id(graph, counts, allow_dense1=allow_dense1)
        if key in seen or len(output) >= budget: return
        seen.add(key)
        output.append({"id": key, "graph": graph, "dense_counts": {name: list(counts[name]) for name in GRAPHS[graph]},
                       "origin": origin, "status": "unmeasured"})
    if not ranked_anchors:
        require(len(varying_layers) == 1, "Initial coarse search varies one new layer at a time")
        layer = varying_layers[0]
        for allocation in coarse(WIDTHS[layer], include_scaled_prior=layer == "D4"):
            origin = {"kind": "pure-or-coarse", "layer": layer}
            if layer == "D4" and allocation == tuple(n // 2 for n in DENSE1):
                origin.update(kind="scaled-dense1-mix-hypothesis", source_counts=list(DENSE1),
                              interpretation="Transfer hypothesis only; the later layer requires its own native measurement")
            add({**fixed, layer: allocation}, origin)
    else:
        anchors = ranked_anchors[:3]
        for a, b in combinations(anchors, 2):
            for t in (Fraction(1, 2), Fraction(1, 4), Fraction(3, 4)):
                counts = dict(fixed)
                for layer in varying_layers:
                    counts[layer] = blend(a["dense_counts"][layer], b["dense_counts"][layer], t, WIDTHS[layer])
                add(counts, {"kind": "interpolation", "parents": [a["id"], b["id"]], "fraction": str(t)})
        for anchor in anchors:
            for layer in varying_layers:
                amount = steps[layer]
                require(type(amount) is int and 1 <= amount <= WIDTHS[layer], "Invalid integer neighbor step")
                center = anchor["dense_counts"][layer]
                for donor in range(5):
                    if center[donor] < amount: continue
                    for recipient in range(5):
                        if donor == recipient: continue
                        vector = list(center); vector[donor] -= amount; vector[recipient] += amount
                        add({**anchor["dense_counts"], layer: vector}, {"kind": "adjacent-count-transfer", "parent": anchor["id"],
                            "layer": layer, "step": amount, "donor": donor, "recipient": recipient})
    return {"schema": "growth-count-proposals-v1", "graph": graph, "count_order": list(ORDER), "budget": budget,
            "steps": steps, "candidates": output, "candidate_count": len(output),
            "limitation": "Count interpolation is not interpolation of policy outcomes; all new candidates require native measurement."}
