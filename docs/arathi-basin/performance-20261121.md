# Coppermere performance follow-up, 2026-11-21

The existing renderer already culls or fades some props and grass and reduces
detail for distant actors. It does not yet have a general geometric terrain
level-of-detail system. The detailed Coppermere terrain used in this check has
2,726,336 submitted triangles when drawn in full.

The shared renderer now partitions sufficiently large hyperbolic terrain meshes
into consecutive index ranges and conservatively rejects ranges wholly outside
the camera's clip volume. It does not reorder terrain or water, alter vertex
positions, simplify geometry, or affect collision and support. Other geometry
types fall back to the full draw. The implementation is visibility culling, not
geometric LOD. A mode-specific height-recipe fast path avoids evaluating rock
folds when the surveyed slope already gives them zero exposure; it retains the
same terrain movement and support tests.

The same procedural height callback now keeps a bounded, per-thread memo of
exact input coordinates, scoped to the immutable landscape content and its
lifetime. It distinguishes signed zero and authoring mode, and never caches
nonfinite input or output. It does not approximate positions or change movement
rules. A temporary probe observed a 17.5% exact-key hit rate over a native
fixture including map creation and match work. It was removed after measurement.
An opt-out permits the same executable to exercise the original calculation.

The exploratory 1440 × 900 third-person runs used the same assets, a hidden
window, generated movement, a 110-game-second warmup, and 15 seconds of measured
wall time. Both moved the actor and camera. The unculled baseline submitted
2,726,336 terrain triangles per frame; the culling-only run averaged 831,432, a
69.5% reduction, with an average of 82 visible contiguous ranges. Four matched
native frames, including the Company-side approach, were byte-identical before
and after the changes. A separate before/after test of 4,091 deterministic
points produced byte-identical height, water, boundary and walkability results.

These runs overlapped another GPU evaluation and other machine activity, and
the culling-only executable also included the height-recipe fast path. They do
**not** establish an isolated FPS improvement. The recorded baseline and culling-only mean
frame times were approximately 58 and 66 ms respectively; the renderer's
submitted geometry fell, but the observed overall frame rate did not improve.
Native timing identified movement over the terrain as the dominant measured CPU
work. Simulation advanced 8.6 and 7.6 game seconds during the respective
15-second windows, so neither run kept up with real time under those conditions.
The 3D frame, profile distributions and comparison are retained under
`out/coppermere-handedness-20261121/evidence/`.

A later full-client run with the memo enabled used the same frozen assets and
catalog fingerprint. It recorded approximately 19.0 FPS and 9.53 simulation
seconds in 15.10 wall seconds, compared with 15.18 FPS and 7.6 simulation
seconds in the earlier culling-only run. Both were moving-player profiles;
the actor eventually met an obstacle, and the two executable builds and shared
machine load were not identical. This suggests improvement but cannot isolate
the cache's contribution. The result was still slower than real time.

With the memo disabled and enabled, the same headless native-order fixture passed
both times and printed byte-identical output, including its source-distance,
terrain, structure and crossing checks. The two runs took 82.34 and 75.17
seconds respectively, including startup and field creation. This single pair
overlapped other activity, so the observed 8.7% elapsed-time reduction is
exploratory rather than an isolated benchmark. A focused in-memory test also
compares the callback with the uncached recipe across replaced and retired
content, authoring transitions, adjacent and signed-zero coordinates, and
concurrent evaluations. The 4,091-point audit was byte-identical with the memo
disabled and enabled. The `coppermere_height_cache` CTest and the native camera
test passed in the final build; the latter walked the Company-side bridge with
camera-relative input.

The generic atlas drag, release and tactical-map checks passed after updating
the diagnostic's stale pointer positions. Camera and route checks are separate
from physical input-device verification. Interior and other-mode views have not
all been requalified against every culling boundary; the clip test conservatively
falls back to drawing when it cannot establish a finite bound. An isolated,
repeatable performance run without competing work remains necessary to quantify
the effect on frame times and simulation speed.
