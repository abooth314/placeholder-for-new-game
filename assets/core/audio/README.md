# Audio pack authoring

An installed, explicitly selected pack can declare `modules/audio.json` with
schema 1 and optional `banks`, `scores` and `definitions` arrays. Paths are
relative to that pack, contained by the shared input reader, bounded to 512 KiB
each and included in the catalog fingerprint. The module itself is bounded to
128 KiB. No live world retains a reader or opens these files again.

```json
{
  "schema": 1,
  "banks": [{"patches": "audio/patches.json", "cues": "audio/cues.json"}],
  "scores": ["audio/music.json"],
  "definitions": ["audio/routing.json"]
}
```

The patch, cue and music schema 1 formats retain their existing synthesis and
score semantics. A bank keeps local numbered cue ordinals and its own patch
namespace. A bank row with `mount_format: true` accepts the existing combined
mount patch/cue file; give that same relative file for both paths. Unchanged
recipes reuse the background-prepared waveform cache. A cue changed by a pack
is synthesized for its session and replaces that cue's cached view.

Each bank admits 256 cues and 320 authored seconds, with the existing patch,
layer and 24-note score bounds. The selected core and session banks together
admit 512 cues and 640 seconds; this replaces the previous separate common and
session memory bounds. The mixer still admits 24 voices and 12 selected moving
or ambient sources. Scores retain the four-minute period bound, eight native
instrument waveforms, sample-clock scheduling and full written track periods.
The combined score library admits 96 tracks and 128 playlists. Nothing selects
a track by its spelling or truncates it at a simulation tick.

## Repeated one-shots

An optional cue-level `rate_spread` sets the maximum fractional change in
playback rate on successive full-length one-shots. The default is zero and
the upper bound is 0.04. For example, 0.017 allows up to 1.7 percent variation
around the authored rate. Pitch and duration change together. The cached
waveform, event time, priority and gain remain unchanged.

The first admitted voice plays at the authored rate. Later takes follow a
deterministic sequence per cue that resets on world clear. Loops, emitter
voices, sample slices and requests with a non-unit rate bypass the sequence.
Use the emitted `rate` in the native mixer trace to check repeats. Offline cue
previews render the original take.

## Routing

`routing.json` has schema 1 and optional collections:

- `abilities`: `{id, cast, impact}` rows. IDs are catalog ability IDs. Each stage
  names a cue or is empty. `ability_cue(catalog, id, stage)` is a pure lookup and
  returns an empty view for an unbound ID; it never constructs a cue name.
- `policies`: `{id, cue, prefix?, range?, priority?, minimum_distance?, delay?,
  audience?}` rows. Later selected rules take precedence. An audience is
  `automatic`, `world` or `listener`; automatic preserves the cue's placement.
- `bindings`: `{id, cue, alternate?, gain?, delay?, offset?, duration?, range?,
  priority?, rate?, audience?, ambience?, own_team_only?, phase?}` rows.
  `offset` and `duration` select sample seconds. `phase` requests a music phase
  when the event is emitted. Optional `period_ticks`, `cooldown` and `position`
  supply repeat scheduling and an actor-local position to native observers.
- `materials` and `armor_gear`: maps from native material/armor names to cues.
  `material_bindings` maps a channel to material-to-binding tables, used for
  observed rolling chassis. Sound choices never change movement or contact.
- `props`: ordered emitters, each with an `id`, `cue`, optional exact `visual`
  or `prefix`, and `anchor` (`object`, `torch`, `candle`, `lantern`, `fortress`).
  `offset` is in the object's scaled physical tangent frame. `height_fraction`
  and `minimum_height` support canopy attachments. `cue_overrides` allows
  selected visual IDs to use a second cue. `gain`, `range`, `priority`,
  `interval`, `index_stride` and `interval_variants` preserve authored local
  repetition. Zero interval offers a continuous source, with the cue's loop
  flag controlling playback. A disabled object cannot emit.
- `areas`: `{id, binding, source_offset?, underground?, crypt?, grove?,
  material?, surface?}` rows. Conditions observe native terrain and cover.
  `grove_radius` on a prop contributes to the grove observation. River bindings
  in `rivers` attach to native current, crossing, bank and eddy queries.
- `animals`: `{id, binding, motion, unit?, minimum_speed?, maximum_speed?}`
  rows, with native `graze`, `crawl` and `fly` motion observations. Each binding
  supplies a nonzero period. These cannot command an animal.
- `foot_reactions`: `{id, visual, material, minimum_height, cooldown, binding}`
  rows observe a completed native foot contact on that support.
- `feedback`: `{kind, bindings}` rows add bounded secondary sounds to native
  committed events, such as stone fragments and a distant report.
- `music_routes`: `{map, phase?, playlist}` rows select a prepared playlist.
  An exact map/phase wins, then `*`/phase, then the map's unqualified route.
  Otherwise the existing playlist keyed by map is used; an unscored map is
  silent. A route changes the ordinary playlist request and uses its existing
  fade. The `title` key remains the ordinary menu playlist.

The crypt bell uses the same prop scheduler: `phase_seconds`, `phase_jitter`,
`window`, `window_seconds` and `spot_budget` retain its authored cadence.
`below_cue` and `below_portal_role` select a muffled cue and nearest native
entrance when the listener is underground. `propagate` delays by native
source-listener distance at 343 m/s. `above_only`, `role` and `wisp_binding`
support the existing environment observers without recognizing cue names.

Duplicate definitions in one format require the selected pack's `replace: true`
permission. A pack may provide both legacy and layered recipes for its own cue
identity; stock animal sounds already do this. That pair retains the layered
waveform and original legacy range/priority. Definition ownership comes from
the selected source pack, rather than the ID's spelling. Across distinct packs,
the later owner must have `replace: true`, whether it replaces a legacy recipe
with a layered one or the reverse. A permitted later legacy definition takes
precedence over the older cached layered waveform. A replacement updates a
complete definition. Missing cues, bindings, tracks,
materials, exact visual attachments and invalid ranges reject preparation
before the immutable `AudioContent` is published. Empty stage/cue bindings
allow deliberate silence or a phase-only event. The native event publisher,
surface support, placement, attenuation, occlusion, oscillator and instrument
design, priority scheduler, device I/O and simulation outcomes remain native.

Mode clients call `emit_mode(mode, event_ordinal, point, alternate, own_team)`.
This resolves `mode:notice:ordinal` through the same binding table. A mode's
native observation chooses the ordinal and supplies a committed point; its
pack chooses the cue, mix settings, audience and phase. `emit_bound` handles
other event IDs and `bound_emitter` resolves continuous sources through the
same data. World-lifetime storage owns every returned string view.

`content_audio` is the silent native acceptance case. It creates a fresh enabled
pack, validates transactional rejection and byte fingerprints, exercises a real
player and bot slot cast and the normal mixer/music consumers, and retains a
bounded stereo WAV plus native positional trace. Such evidence does not assert
physical-device listening, controller operation or another platform.
