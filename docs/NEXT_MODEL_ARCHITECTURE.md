# Next autonomous model architecture plan

Architecture selected and implementation authorized on 19 November 2026.
The new family is `autonomous-typed-clocked-v1` (Autonomous Typed Clocked).
It has a separate observation schema, graph, checkpoint identity, and independent
random initialization for every class. Earlier model families remain available.

The implemented family uses Grokfast and a serial **input -> Dense 1 -> LSTM 1 ->
Dense 2 -> LSTM 2 -> Dense 3 -> LSTM 3 -> Dense 4 -> outputs** core. There are
three LSTM layers, with a dense layer between each pair, plus input and final
dense stages. LSTM 1 updates every decision; LSTM 2 and LSTM 3 each have a
learnable clock shared across that entire layer. Inputs describe physical
meaning explicitly: direction as phase, capacity as magnitude, progress as an angle,
and independent scalars as scalars. Each dense layer contains groups of
neurons with different activation functions. Selected widths and activation
groups are recorded below. The encoding and activation choices are the starting
design, rather than claims of demonstrated improvement in this game.

Numbers such as **old 14** refer to the numbered input inventory in the design
discussion. They identify old complex pairs, not positions in the new layout.
The crosswalk below accounts for every old reference from 1 through 167.

## 1 Selected architecture

| Item | Decision or working assumption |
| --- | --- |
| Core order | Input, Dense 1, LSTM 1, Dense 2, LSTM 2, Dense 3, LSTM 3, Dense 4, output heads. Exactly three LSTM layers and four dense layers. |
| Recurrent timing | LSTM 1 updates every policy decision. LSTM 2 and LSTM 3 each learn a periodic update gate with one period per whole layer and class; fixed schedules provide comparison baselines. |
| Learning | Recurrent actor-critic with Grokfast. Preserve behavior probabilities for the commands actually sampled. |
| Class independence | Carry forward the fully independent design: each class owns all learned parameters and Grokfast averages. Bots of the same class can train their class network together. |
| Dense activations | Several fixed activation groups within each dense layer, with learned connections into every group. No expert router is required. |
| Selected widths | Dense 768, LSTM 384, Dense 512, LSTM 384, Dense 512, LSTM 384, Dense 384. LSTM widths count complex cells. |
| Pool encoding | Health, ability resource, and stamina use compressed capacity as radius and fractional fullness over a half-circle as phase. |
| Orientation | Yaw and pitch become two separate unit complex inputs. |
| Measurements | Preserve physical horizontal vectors; stop pairing unrelated scalar measurements just to fill a complex slot. |
| Boolean observations | Known false is -1 and known true is +1. Validity and missingness are explicit. |
| Timers | Each timer has its own duration/progress complex value, with a causal duration record and known/active state. |
| Input changes | Overhaul all input families, including object rows, categorical values, masks, and previous outcomes. |
| Output changes | Use heads appropriate to directions, signed controls, independent requests, pointers, and expected return. |
| Input and pointer dimensions | 534 self columns and 204 columns per object, retaining 25 actor and 39 scene slots: 13,590 independently typed columns total. Pointer queries read the 204 object descriptors. A scalar occupies its own real column. |
| Work boundary | Implement and qualify this separate family. Native outcomes remain simulation-owned; validation uses isolated agent profiles and outputs. |

The candidate remains a separate family from Autonomous Complex Independent
Grokfast. Changed observation meanings and graph structure require a new
checkpoint identity and fresh initialization. Existing weights are not
semantically compatible merely because some array lengths might match.

## 2 Core data flow

```text
Typed observation packet
        |
Dense 1 with mixed activation groups       768 complex units
        |
Complex LSTM 1                            384 complex cells, every decision
        |
Dense 2 with mixed activation groups       512 complex units
        |
Complex LSTM 2                            384 complex cells, learned clock
        |
Dense 3 with mixed activation groups       512 complex units
        |
Complex LSTM 3                            384 complex cells, learned clock
        |
Dense 4 with mixed activation groups       384 complex units
        |
Typed action and value heads
```

For the initial design, Dense 1 receives one deterministically packed packet
containing self features and masked object rows. The packing itself has no
learned layers. Thus the first learned operation after the input is Dense 1.
Keep the current 25 actor and 39 scene slots as a comparison starting point;
these capacities are fixed for schema v1. Stable lifetime-key slots retain
admitted identities when enumeration order changes; removing an identity frees
its slot. Test sensitivity to row permutations. Do not imply that row order
is a physical relationship between objects.

LSTM 1 is intended to support immediate motion and combat context, LSTM 2
intermediate context, and LSTM 3 longer goals and event history. LSTM 1 updates
on every policy decision. Each deeper layer learns its own periodic clock as
specified in section 8.3. These are initialization and training intentions;
the network is not guaranteed to learn that division or preserve the ordering
of the learned periods. There is no second policy state in the UI or Lua.

The policy keeps the native three-tick decision cadence as the initial
comparison setting. Replay begins from the existing 16 burn-in and 32 learning
decisions, with all three layers' hidden/cell states and both clock states
saved at the sequence start. Longer memory does not by itself lengthen
gradient credit assignment. Policy cadence, recurrent clocks, replay lengths,
and goal-selection cadence are separate experiment variables.

Real scalar inputs remain real independent features. A complex dense unit can
combine them through separate learned coefficients alongside complex inputs:
`u = W_complex * z + W_scalar * x + bias`. Packing two scalar values into a
GPU buffer must not impose the rotation-and-scale constraint of treating them
as one semantic complex number.

Pointer heads can use the corresponding observed object descriptors as keys
and Dense 4 as their query source. These are output readouts, not additional
dense or recurrent stages in the core. Ordinary action heads have no raw-input
shortcut around the serial core.

## 3 Encoding vocabulary

These functions define the proposed input meanings. Input functions are fixed
feature transforms; the dense and recurrent nonlinearities in section 8 are
separate. Do not apply the old componentwise `0.5 * asinh` after constructing
a phase-bearing value: that would generally change its intended phase.

Every scale `S` is positive, versioned with the input schema, and shared across
the relevant training and evaluation environments. Choose scales from physical
units and representative ranges. Avoid changing them per example or silently
per class; such changes alter feature meaning.

| Code | Encoding | Meaning and starting activation choice |
| --- | --- | --- |
| P | `q = current / capacity` when capacity > 0; otherwise 0. `z = g(capacity; S) * exp(i*pi*q)`. | Pool capacity and fullness. Preserve this input geometry; give the first dense stage a radial activation group. |
| A | `z = exp(i*angle)` | One physical angle per complex value. Preserve unit magnitude at the input. |
| V | `z = (forward + i*right) / S` | A physical horizontal vector. A common positive scale preserves direction. |
| S | An independent scalar: `x/S` for bounded quantities, or signed `0.5*asinh(x/S)` for a wide signed range. | Real scalar input; use ordinary learned projections and a scalar/split activation group. |
| B | `b = +1` if true, `-1` if false. | Known binary observation; preserve its sign at the input. |
| BP | `z = B(flag_a) + i*B(flag_b)` | Two related flags; magnitude is constant sqrt(2), and the quadrant carries the two bits. The components remain literally -1 or +1. |
| T | `p = 1 - remaining / duration`; `z = g(duration; S) * exp(i*pi*p)`. | Duration and completion progress. Use separate known/active flags; details below. |
| C | A named category represented by a signed one-hot vector, followed by the first dense projection. | Avoid artificial ordering or circular adjacency between unrelated categories. Known category entries are -1/+1. |
| M | One B observation per named capability or receipt, plus exact native eligibility masks outside the network. | A bitmask is not presented as a large ordinal scalar. |
| K | Two stable unit complex codes derived from an opaque key, plus exact identity outside the network. | Approximate identity matching without presenting ID numbers as distances. |

Use `g(a; S) = 0.5 * asinh(a/S)` for nonnegative capacities and durations as
the initial compression. It is monotonic, zero at zero, and logarithmic for
large values. A zero-capacity pool produces zero and has a separate
`pool_present = -1` observation. For legal bounded pools, `q` is in [0,1].
If another mechanic permits values outside its nominal capacity, preserve that
excess separately rather than wrap it around the half-circle or silently
erase it with clipping.

Unknown observations are zero-filled with an explicit known/present mask.
Zero padding is not an assertion that every Boolean field is false. Valid
false observations are -1; unobserved fields have no asserted Boolean value.
Metadata masks use native bits and are not subject to the -1/+1 neural
observation convention. No input gains private information through its mask.

### 3.1 Why yaw and pitch are separate

Old 4 combines two unrelated angles as real and imaginary coordinates.
Replace it with `yaw_phase = exp(i*yaw)` and
`pitch_phase = exp(i*pitch)`. Yaw is continuous across its wrap. Pitch keeps
the native restricted pitch range; it is not treated as unrestricted physical
rotation. Both values have magnitude one.

### 3.2 Flags and their activation

Old 13 remains a mounted/mounting pair, now
`B(mounted) + i*B(mounting)`. Radius is constant; phase carries the state.
Single flags are real -1/+1 features. Do not rectify these raw values before
the first learned projection. Doing so would discard the requested false
sign. Dense groups may subsequently learn phase-sensitive or componentwise
features from their weighted inputs.

### 3.3 Timer duration and progress

Each cast, windup, recovery, cooldown, disable interval, and timed objective
gets its own T value. Duration is the peak/total for that interval, not the
remaining time. At the start the angle is zero; at completion it is pi.
Magnitude therefore preserves the interval's timescale while angle reports
progress. Unrelated timers are never the real/imaginary halves of one value.

Capture the effective duration when the simulation starts the interval, or
use its public effective duration descriptor. Associate it with actor lifetime,
timer kind, and interval generation. Restarting a cast or cooldown starts a
new record. An extension revises the record from the observed change. Never
retain the maximum from an unrelated earlier cast. This duration record is
deterministic simulation/observation bookkeeping, not a new AI outcome owner.

When only a remaining time is observed, the implemented encoder keeps an
independent compressed remaining-time scalar, emits zero for the T token, and
marks `duration_known = -1`. It does not invent progress or carry a duration
maximum from another interval. Extra-ability cooldown durations are recorded
when native admission starts the cooldown, including delayed conceal recovery.
For another actor, retain the last permitted observation and its age. A hidden
cancel or restart must not update that actor's timer through fog.

Use known, active, and ready/completed observations to distinguish absent,
instantaneous, active, cancelled, and finished intervals. A known zero-duration
operation uses zero for T and its explicit ready/completed state. A completed
cooldown may retain its duration with angle pi until a new cooldown begins;
an inactive cast uses zero plus its state/receipt. Handle the zero denominator
explicitly. Clamp numerical roundoff only after checking the interval record;
an unexplained remaining time greater than the recorded duration is a record
update or unknown-duration case.

### 3.4 Terrain height and support

**Support** means that the native walking-surface query found an admitted,
clear support at the sample location. It can be terrain, a structure floor,
or another supported surface. **Segment** is the native direct connection
check between the body and that support. It includes terrain/support admission
and static clearance checks. A passing segment is not proof that every future
movement succeeds, nor an arbitrary route distance or a screen-space line.

The existing input merges them as `support_found && segment_passed`. The new
packet exposes `support_found` separately and retains the direct-clear result.
A missing support has no measured height; it is not a measured flat surface.

The suggested formula was:

```text
z = abs(h) * (sign(h) + i*B(direct_clear)) / sqrt(2)
```

This puts height sign on the real axis and clearance on the imaginary axis.
That follows the written formula; the earlier verbal axis assignment was
reversed. A rotation remains possible, but one convention must be frozen for
a model version.

At `h = 0`, this formula erases clearance. It also changes direction abruptly
for arbitrarily small positive versus negative heights. The proposed starting
refinement keeps the same sign assignment while making the height direction
continuous and preserving flat-ground clearance:

```text
x = h / S_height
r = r_floor + g(abs(h); S_height)           r_floor > 0
z = r * (x + i*B(direct_clear)) / sqrt(x*x + 1)
```

Thus real sign is height sign, imaginary sign is clearance, and magnitude is
a monotonic encoding of absolute height with a positive floor. Flat clear
support is `+i*r_floor`; flat blocked support is `-i*r_floor`. If support is
missing, emit a zero height token and `support_found = -1`. Keep the clearance
flag available as its own B feature as well, so it is not numerically weak
when the height component dominates. The literal diagonal formula is an
alternative ablation, with a positive radius floor and a defined zero case.

Keep the 24 sample locations initially: 1, 4, and 12 metres at forward,
forward-right, right, back-right, back, back-left, left, and forward-left.
These positions stay relative to the body using native geometry. A different
sampling lattice is a separate experiment.

## 4 Clarifications for the movement inputs

| Old refs | Current physical meaning | Proposed treatment |
| --- | --- | --- |
| 6 | Grounded currently means not airborne, not swimming, and supported by the native support query. Standing on a floor or platform can count. Zero vertical velocity alone does not establish grounded state. | Keep vertical velocity as a scalar and grounded as a separate B flag. Add an explicit movement-mode category when available. |
| 7-8 | Supporting-platform motion is the velocity of a carrier/support transported into the actor's local frame. A present platform can be stationary. Current measured body velocity includes platform motion. | Keep platform F/R as V, platform U as S, and platform-present as B. Preserve old 5 as the measured body vector; the two observations let the learner distinguish carried motion from propulsion. |
| 9 | Real is base on-foot speed / 8. Imaginary is (currently available forward speed - base on-foot speed) / 8. Mounts, sprinting, weapon state, guarding, disabling, and movement mode can alter available speed. This is capacity, not actual movement. | Replace the mixed pair with separate base-speed and current-forward-capacity scalars. No hidden subtraction convention remains. |
| 10 | Real is available sideways speed / 8. Imaginary is a look-rate limit in radians/second, normally 270 degrees/s or 165 degrees/s while sufficiently guarding, and zero when disabled. | Separate side-speed capacity and look-rate capacity scalars. They have different units and different uses. |
| 11 | Available jump impulse speed and sprint forward speed; zero can mean unavailable. | Two independent real scalars, as requested, plus availability flags. |
| 12 | Available swim propulsion and available airborne propulsion. The old air field is nonzero while airborne; it is not a general promise that the actor can fly freely. | Two independent real scalars and mode/availability flags. |

Physical world positions remain native points and tangent vectors. Network
encodings are observations, not alternative world geometry. Relative offsets
use native log maps, velocities use transport, and route lengths stay distinct
from ambient distances.

## 5 Complete self input crosswalk

Each row describes the proposed semantic fields. A row may expand into several
real or complex inputs. Removing the old padding and splitting measurements
means that the new input dimension is not 128 by assumption.

| Old ref | Current contents | Proposed encoding and disposition |
| --- | --- | --- |
| 1 | Health and maximum health | P health, with effective maximum as compressed radius and health fraction as phase; pool-present B. |
| 2 | Ability resource and capacity | P resource; resource-kind C and pool-present B identify Mana/Rage/Focus/Energy or no pool. |
| 3 | Stamina and capacity | P stamina and pool-present B. |
| 4 | Yaw and pitch | Two separate A values, each with magnitude 1. |
| 5 | Measured F/R velocity | Keep the physical V pairing. Use a common linear physical scale, without independent axis compression. |
| 6 | U velocity and grounded | Separate signed S velocity and B grounded; see section 4. |
| 7 | Platform F/R velocity | V with the same velocity convention as 5. |
| 8 | Platform U velocity and platform presence | Independent S and B. A stationary present platform is distinct from absence. |
| 9 | Base speed and forward speed delta | Separate nonnegative S base speed and S available forward speed. |
| 10 | Side speed and look-rate limit | Separate S values with separate physical scales. |
| 11 | Jump and sprint capacities | Independent S values and B availability, preserving the user's scalar choice. |
| 12 | Swim and air capacities | Independent S values and movement-mode/availability observations. |
| 13 | Mounted and mounting | BP with components -1/+1; retain these two flags as requested. |
| 14 | Mount time remaining and mount availability | T mount-cast duration/progress, plus independent B cast-active and B mount-available. |
| 15 | Water depth and breath remaining | S depth plus water-present B; P breath using the effective breath capacity, with mouth-submerged/water-mode observations. No depth/breath artificial pair. |
| 16 | Vehicle control and attachment/seating | BP or two B scalars, plus controlled-body kind C; preserve both distinctions. |
| 17 | Windup and recovery remaining | Two independent T values. Capture each phase's peak/effective duration separately. |
| 18 | Weapon elapsed time and guard amount | Weapon-phase C plus that phase's T progress; guard amount is an independent normalized S in [0,1]. Do not infer a denominator for elapsed time from unrelated phases. |
| 19 | Disable and recoil remaining | Separate T values and known/active flags. Preserve disable kind when publicly known. |
| 20 | Prior requested yaw/pitch rates | Two signed real S controls, normalized by their known rate scales. Rates are not absolute unit-angle orientations. |
| 21 | Prior requested F/R movement | One V-style complex command in the unit disc; no second normalization by capacity. |
| 22 | Measured yaw/pitch change | Separate signed S angular changes and an elapsed interval scalar. A wrapped delta is not an absolute orientation. |
| 23 | Measured F/R displacement | One V-style displacement with its own metre scale and interval metadata. |
| 24 | Measured U displacement and command-valid flag | Separate signed S and B. Keep command-valid distinct from action-admitted. |
| 25 | Prior action ID and requested-trigger integer | Prior canonical request vector M, with one -1/+1 observation per command. Remove the packed ordinal bitmask and categorical/button duplication. |
| 26 | Own class and faction indices | Class still selects the independent parameter bank as metadata. Give the network body/role and team-relative categories where useful; faction uses C or a stable identity code, never faction number as size. |
| 27 | Two deterministic life seed components | Preserve a controlled per-life random feature for symmetry breaking, with zero mean and a fixed known scale. It is not a physical direction; document its distribution and keep it independent of outcomes. |
| 28-32 | Reserved zero pairs | Remove from the semantic schema; padding is explicit storage only. |
| 33-56 | 24 height/direct-clear terrain samples | Per sample: the terrain complex encoding in section 3.4, support-found B, and direct-clear B. Preserve the sample direction and radius labels. |
| 57-80 | Reserved zero pairs | Remove from the semantic schema. |
| 81 | RB cooldown remaining and cost | RB cooldown becomes its own T. Cost becomes separate normalized metadata/observations as in section 6. |
| 82 | RB reach and radius | Two independent nonnegative S measurements; neither is an angle. |
| 83 | RB readiness and zero | B readiness plus ability-present/known state. |
| 84 | Reserved zero pair | Remove. |
| 85 | LB cooldown remaining and cost | LB T plus separate normalized cost observations. |
| 86 | LB reach and radius | Two independent S values. |
| 87 | LB readiness and zero | B readiness plus ability-present/known state. |
| 88 | Reserved zero pair | Remove. |
| 89 | Both-button cooldown remaining and cost | Both-button T plus separate normalized cost observations. |
| 90 | Both-button reach and radius | Two independent S values. |
| 91 | Both-button readiness and zero | B readiness plus ability-present/known state. |
| 92 | Reserved zero pair | Remove. |
| 93 | General cooldown and weapon-phase integer | T general cooldown plus phase C. |
| 94 | Weapon-style integer and effective reach | Weapon-style C plus S reach. |
| 95 | Minimum range and projectile speed | Independent S values, with projectile-present B. Keep zero-range and absent-projectile distinct. |
| 96 | Primary mana cost and secondary cooldown | Resource-aware cost fields plus independent T secondary cooldown. |
| 97 | Capability integer and mechanical flag | M named capability flags plus B mechanical. |
| 98 | Body radius and signed combat-duration encoding | S body radius; B in-combat plus elapsed combat/idle S values. Keep the two states explicit rather than sharing one nonlinear scalar. |
| 99 | Held-rune remaining time and path-failed | T rune interval plus B path-failed. |
| 100 | Awaiting route and zero | B awaiting-route; add a named route status C if supported by the native observation owner. |
| 101-104 | Reserved zero pairs | Remove. |
| 105-111 | Accepted button receipts | M per-command native admission receipts, including every command in the new output schema. Keep requested and accepted vectors separate. |
| 112 | Measurement age and selected-action receipt | S elapsed measurement age, measurement-known B, and per-command receipts. Drop the single selected-action receipt after categorical/button deduplication. |
| 113-116 | Reserved zero pairs | Remove. |
| 117 | Has goal and last use accepted | Two B observations; add per-object current-goal/current-focus flags for identity association. |
| 118 | Own/opposing score fractions | P per team if a meaningful score cap exists, with compressed cap radius and score fraction phase. Use separate S scores plus cap-known B in uncapped modes. |
| 119 | Time left and carrying flag | T match-duration/progress when duration is known, plus B carrying; use S elapsed/remaining time and timer-known flags for uncapped modes. |
| 120 | Score cap and zero | Merge the cap into the score encoding; keep cap-known/unlimited state explicit. |
| 121-128 | Reserved zero pairs | Remove. |

For terrain references, 33-40 are the eight directions at 1 m, 41-48 repeat
them at 4 m, and 49-56 repeat them at 12 m. All Boolean observations above use
the -1/+1 rule before any learned dense projection.

## 6 Ability costs and public action descriptors

Keep cooldown and cost separate. A cooldown is a time process; cost is a known
resource requirement. A fixed cost is not inherently an unlearnable input:
resource levels, capacity, readiness, and the consequences of spending vary.
If it is literally constant for a class, its contribution can behave like a
learned bias. That does not mean the learner must rediscover a rule the native
simulation can already expose consistently.

The proposed descriptor for each ability/request contains its semantic kind,
resource kind, cost, range, area radius, cooldown duration, and public readiness
requirements. Expose `cost / effective_pool_capacity` as a real scalar when a
pool exists, plus pool/cost-known flags and the native eligibility mask.
Do not assume every cost spends the currently displayed resource or Mana;
read the actual typed native cost definition, including stamina or other costs.
An absent required pool is unavailable, not a free zero-cost ability.

The first version need not add both cost fraction and affordability margin.
Cost fraction plus pool fullness already supplies the comparison. An explicit
margin `(available - cost) / capacity` is an optional ablation. No balance
randomization is required merely to justify including cost. If costs are varied
in a later training study, treat that as an explicit environment change.

Known self descriptors may come from catalog/native values. Other actors'
ability and resource descriptors must obey visibility and public-knowledge
rules; do not read their live private resource amounts through an ID. Native
readiness says whether a command is admissible, not whether an attack will hit
or which target should be chosen.

## 7 Complete object and metadata crosswalk

Use a common semantic schema with typed optional actor and scene fields. A
field does not change meaning merely because the object occupies a different
slot. Preserve the last permitted observation, its age, field-known state, and
exact native lifetime identity. Do not update cached health or timers from
hidden live actors.

| Old ref | Current contents | Proposed encoding and disposition |
| --- | --- | --- |
| 129 | Present and coarse-kind integer | Exact padding mask plus B present for admitted rows; kind C from typed descriptors. |
| 130 | Relative F/R position | V in native metres with a common positive scale. |
| 131 | Relative U position and ambient distance | Independent signed S height/offset and nonnegative S ambient distance; geometric-direction-known B handles antipodal ambiguity. |
| 132 | F/R velocity | V after native transport into the observer frame. |
| 133 | U velocity and observation age | Separate signed S velocity, S age, and age-known B. Remove the -1 seconds sentinel. |
| 134 | Relation integer and visibility | Relation C for ally/neutral/hostile, plus B visible. Relationship is nominal, not an ordinal magnitude. |
| 135 | Health fraction and maximum; scene maximum often absent | P health only when capacity is permitted and known. If only fraction is known, use a unit half-circle fraction plus capacity-known B; do not invent a capacity for scene objects. |
| 136 | Facing yaw and pitch | Two independent A values, with orientation-known flags. |
| 137 | Actor radius or scene use radius, and attack reach | Separate named S body-radius, S interaction-radius, and S weapon-reach fields with validity. Their meaning no longer depends on row type. |
| 138 | Actor class and weapon-style integers | Class/body-kind C and weapon-style C with known masks. Values are not numeric distances. |
| 139 | Guard amount and weapon elapsed time | Guard S; weapon-phase C plus T interval progress if its duration is known/estimated. |
| 140 | Last-seen windup/recovery remaining | Separate T values with duration-known/active state and last-seen age. No hidden countdown truth. |
| 141 | Airborne and mounted | BP or independent B flags. |
| 142 | Focus and goal eligibility | Independent B observations plus authoritative native masks. Retain current visibility/public-knowledge admission rules initially. |
| 143 | Use eligibility and occupancy | Independent B values with state-known information. Occupancy is not inferred from an unknown zero. |
| 144 | Two low-word ID fractions | K identity features derived from the full permitted opaque key; exact 64-bit IDs remain external to the neural numeric representation. |
| 145 | Actor capabilities/mechanical; scene Site/Flag bits | Named actor M/B fields; scene semantic-kind C. No shared overloaded positions. |
| 146 | Actor phase/cooldown; scene Stand/Pickup bits | Actor phase C and cooldown T; scene kind C. |
| 147 | Actor stamina/mounting; scene Gate/Commander bits | Actor P stamina only with known capacity, otherwise observed amount S and capacity-known B; B mounting; scene kind C. |
| 148 | Actor combat duration/sneaking; scene Vehicle/Seat bits | Actor combat B plus elapsed S and sneaking B; scene kind C. |
| 149 | Actor height proxy/disable; scene Portal/Supply bits | Named S body-height and T disable; scene kind C. |
| 150 | Actor recoil/guard break; scene Carrier/Cart bits | Separate actor T intervals; scene kind C. |
| 151 | Actor ward health; scene Exit/state-known | P ward capacity/fullness if public and known, otherwise observed ward amount S; scene kind C and B state-known. |
| 152 | Actor zeros; scene available/contested | Named B available and B contested for applicable scene types. |
| 153 | Actor zeros; scene carried/dropped | Named B carried and B dropped. |
| 154 | Actor zeros; scene breached/progress | B breached and a unit half-circle progress value; add a total-duration radius only if it is a real known timed process. |
| 155 | Actor zeros; scene log timer/numeric variant | T timer when a total is known, otherwise remaining S with duration-known B; variant is C. Encode the raw permitted seconds once, not log then asinh then phase. |
| 156 | Actor zeros; scene knowledge mode/current goal | Knowledge C for public/local/landmark; B current-goal and B current-focus across applicable object kinds. |
| 157 | Actor zeros; scene parent flag/ID chunk | B has-parent and K parent identity, with exact identity binding outside the network. |
| 158 | Actor zeros; scene second parent chunk/parent-goal flag | Complete the same K parent encoding; B parent-is-goal. |
| 159 | Actor zeros; scene movement speed/weapon range | Independent S observed move capacity and S range, with field-known masks. |
| 160 | Actor zeros; scene mobile/launcher | Independent B mobile and B launcher. |
| 161 | 32-bit weapon-action eligibility metadata | Map to the canonical semantic request mask in section 9. Retain exact native bits outside feature arithmetic and expose named eligibility observations if useful. |
| 162 | 14-bit button eligibility metadata | Merge with 161 by semantic request, not by arbitrary numeric slot. |
| 163 | Weight-bank/class selector | Remains control metadata; never run it through an activation as a continuous magnitude. |
| 164 | Previous fast hidden state | LSTM 1 hidden state, directly recurrent; 384 complex cells. |
| 165 | Previous slow hidden state | LSTM 2 hidden state, directly recurrent; 384 complex cells. |
| 166 | Previous fast cell state | LSTM 1 cell state, directly recurrent; 384 complex cells. |
| 167 | Previous slow cell state | LSTM 2 cell state, directly recurrent; 384 complex cells. |

LSTM 3 adds its own hidden and cell arrays. The clocks for LSTM 2 and LSTM 3
add pilot-local phase state. These are new recurrent metadata, with no old
input-reference numbers; do not pack them as extra environmental observations.

K uses a deterministic, schema-versioned hash of the full key to generate a
small set of stable unit complex codes, with independent hash streams per
code. V1 uses two codes as approximate association features, not a collision-free
identity system. The command layer always retains the
exact native ID and validates actor lifetime and eligibility. Do not train a
per-ID embedding table that assumes future worlds will reuse the same IDs.

The input schema should be generated from one named definition that also
supplies inspector labels, units, availability, CPU/GPU packing, and migration
identity. Source comments and UI descriptions must not become competing field
definitions. Actor and scene masks prevent padding or unknown values from
participating as observed facts.

## 8 Mixed dense activations and LSTM equations

### 8.1 Dense activation groups

Partition each dense layer's output neurons into the following initial groups.
The selected partition is fixed for a model version;
learned dense weights decide which combinations of inputs feed each group.
All four dense stages can contain multiple groups rather than receiving one
global activation setting.

| Group | Function | Intended contribution and qualification |
| --- | --- | --- |
| Radial tanh | `R(z) = tanh(abs(z)) * z / abs(z)`; `R(0) = 0`, using its smooth limit | Bounded complex features while retaining the phase of the learned preactivation. First choice for the phase-carrying group. |
| Split SiLU | `silu(real(z)) + i*silu(imag(z))`, with `silu(x) = x*sigmoid(x)` | Smooth componentwise interactions that keep some negative response. A starting hypothesis extrapolated from real feed-forward research, not an established winner for this game. |
| CReLU | `max(0, real(z)) + i*max(0, imag(z))` | Sparse componentwise feature detectors. Apply after learned projection, never directly to the raw signed flags. |
| Cardioid | `0.5 * (1 + cos(arg(z))) * z`; value 0 at the origin | Phase-sensitive magnitude gating, while retaining the surviving value's angle. It is not globally rotation-equivariant. |
| Linear | `z` | An unsquashed information path comprising 1/8 of every dense stage. Its long-run stability remains an empirical question. |

The selected proportions in every dense stage are 1/4 radial tanh, 1/4 split
SiLU, 1/4 CReLU, 1/8 cardioid, and 1/8 linear. Dense 1 has 192/192/192/96/96
units; Dense 2 and Dense 3 each have 128/128/128/64/64; Dense 4 has
96/96/96/48/48. Cardioid uses the explicit smooth-origin variant
`0.5 * (1 + real(z) / sqrt(abs(z)^2 + 1e-8)) * z` in both forward and backward
passes. The fixed epsilon is part of schema/graph v1.

Dense 1 should include radial, scalar/componentwise, and phase-sensitive
groups. Dense 2 and Dense 3 mix the preceding memory's output and should retain
both bounded and componentwise groups. Dense 4 supplies features to differently
typed heads; it should retain a linear group rather than forcing every value
through tanh.
These are initial roles, not hardcoded assignments of gameplay decisions.

Use activation-aware initialization and fixed per-group gains to avoid a group
winning simply because its outputs start larger. Track each group's activation
and gradient distributions. Do not normalize every phase-bearing input to unit
magnitude: that would erase pool capacity and timer duration. Likewise, a radial
activation preserves its preactivation's angle; arbitrary learned mixing and
biases do not make the entire network geometrically equivariant.

### 8.2 LSTM starting choice

Use complex candidates and state with real sigmoid gates that read both real
and imaginary preactivation components. The same scalar gate scales both
components of a memory value. This separates retention from an additional
rotation at the gate; complex affine projections still learn rotations and
mixing. This differs from the older families' magnitude-and-phase gates.

```text
input_gate  = sigmoid(real_gate_projection(input, previous_hidden))
forget_gate = sigmoid(real_gate_projection(input, previous_hidden))
output_gate = sigmoid(real_gate_projection(input, previous_hidden))
candidate   = R(complex_candidate_projection(input, previous_hidden))
cell        = forget_gate * previous_cell + input_gate * candidate
hidden      = output_gate * R(cell)
```

Each gate has its own learned projection. Gate sigmoid values are in (0,1);
they are probabilities/fractions internal to the cell, not observed Boolean
flags. The -1/+1 input rule does not apply to them. Do not put another generic
tanh on either LSTM 1 -> Dense 2 -> LSTM 2 or LSTM 2 -> Dense 3 -> LSTM 3 in
addition to the specified group activations and receiving cell's own operations.

Start the deeper layers with longer forget-time priors, selected jointly with
their clock periods. Forget-gate retention and update frequency are different
parameters: slower clocks already stretch retention in simulated time.
Initialization timescales and gate ranges must be selected with replay length
and observed gradients.
Bounded candidate/exposure functions do not guarantee stable training for
arbitrary recurrent weights. Unbounded modReLU plus an explicitly constrained
unitary recurrence is a separate candidate, not a default activation swap.

### 8.3 Learned clocks for the two deeper layers

Use one real trainable period for the whole of LSTM 2 and another for the whole
of LSTM 3. Each class owns its clock parameters and Grokfast averages under the
independent-bank rule. Every pilot owns its three hidden/cell pairs and two
clock phases. A clock is internal recurrent machinery, not an additional LSTM
layer, environment action, or source of privileged observations.

Keep LSTM 1, dense evaluation, and action-head evaluation on every policy
decision. Measure periods in simulated decision intervals; the current
three-tick cadence is 0.1 simulated seconds. Rendering, wall time, fast-forward,
and the optimizer's update frequency do not advance these clocks separately.

The first learned-clock experiment uses a differentiable, periodic time gate
in the style of Phased LSTM. For each deeper layer j, constrain the period by
`tau_j = tau_min_j + (tau_max_j - tau_min_j) * sigmoid(theta_j)`, where theta_j
is an unconstrained real parameter. Advance its pilot-local phase by
`1 / tau_j` per decision, wrapping into [0,1). Initial periods are 4 and 16
decisions. V1 selects bounds 2..32 decisions, phase zero at
pilot-memory reset, and the smooth gate
`q = 0.5 * (1 + cos(2*pi*phase)); k = 0.1 + 0.9*q*q`.
This cosine-squared clock adapts the periodic-gate idea; it is not an exact
replication of Phased LSTM's triangular window. Only periods are trainable;
learning the other gate-shape settings is a separate ablation. Do not round tau and expect a gradient through an
integer modulo/branch to train the clock.

Compute the ordinary candidate cell and hidden state from section 8.2, then
apply the same real time gate k to every complex cell in that layer:

```text
cell_candidate   = forget_gate * previous_cell + input_gate * candidate
hidden_candidate = output_gate * R(cell_candidate)
cell             = k * cell_candidate + (1 - k) * previous_cell
hidden           = k * hidden_candidate + (1 - k) * previous_hidden
```

At k = 0 both arrays are preserved exactly; at k = 1 the full update is
accepted. Intermediate values blend the states, and the same k scales both
real and imaginary components. Specify derivatives at phase wraps and gate
corners. Choose and test gate windows against the discrete decision grid so
noninteger periods cannot silently miss all meaningful openings. A period is
not an exact count of accepted updates for a soft or leaky gate.

Preserve the serial graph. If the final LSTM holds its whole hidden output,
Dense 4 receives unchanged features; reevaluating heads every decision alone
does not supply fresh motion information. Earlier holds also delay information
reaching deeper layers. Measure this effect on reaction latency and moving
targets, including closed-phase leak strength. A new fast-to-head shortcut is
not part of this change and would require a separate architecture decision.

Soft/leaky gating still computes candidate states and makes no automatic
compute-saving claim. Its 0.1 minimum openness keeps a current-information
path through the serial stack, but does not establish adequate reaction speed.
Future timing comparisons should include all layers updating every decision (1:1:1), a
fixed hard schedule (initially 1:4:16), and learned periodic gates. Actual hard
skipping and a content-dependent update controller are later experiments;
their discrete choices need an explicit estimator and replay treatment. Keep
any update-cost penalty or enforced period ordering as a separate, documented
choice rather than silently modifying the learning objective.

Replay must start from all hidden/cell states and clock phases and unroll the
same clock equations through burn-in, learning, and bootstrap. Differentiate
through clock parameters and state-preserving transitions. Save learned clock
parameters with weights, and preserve/reset clock phase with its pilot memory
through the same lifecycle and possession rules. Log learned periods, gate
openness, effective update counts, time since meaningful refresh, and gradients.
The fixed 1:4:16 schedule has only two LSTM 3 updates in 32 learning decisions;
select longer replay if needed within the GPU budget before claiming useful
long-horizon credit assignment. Supervised replay must use the same clocks.

## 9 Outputs and action probabilities

Output interpretation follows the requested physical quantity. A useful input
angle encoding does not imply that a yaw-rate output should be a unit phase.
Keep the native movement, combat, resource, collision, and interaction owners
authoritative. Native admission determines what actually happens.

| Proposed head | Representation and activation | Sampling and interpretation |
| --- | --- | --- |
| Yaw-rate control | Independent real affine mean; sampled latent is squashed by real tanh and scaled to the native rate limit | Preserve sign and zero rate. Do not confuse absolute yaw with a turn-rate request. |
| Pitch-rate control | A second independent real affine mean and tanh squash | Preserve native pitch bounds and the validated combined look budget. |
| F/R movement | One complex affine mean interpreted as a 2D real latent; radial squash `move = tanh(abs(u))*u/abs(u)` with the zero limit | Preserves direction and keeps magnitude below one. Simulation converts the admitted request into physical movement. |
| Canonical action requests | One real affine logit per supported independent semantic request; real sigmoid | Sample Bernoulli requests in Learn; use a documented threshold in Frozen. Eligibility masks exclude unavailable requests. |
| Focus pointer | One real compatibility score per eligible object plus an explicit none choice; masked softmax | Can use a complex query/key match followed by a real projection. Mask using current perception/admission rules. |
| Goal pointer | Separate scores and masked softmax, including none | Retain a selected goal between allowed goal decisions; log whether a selection was active. |
| Value | One unrestricted real affine output | Predict discounted return; no sigmoid, magnitude square, or tanh ceiling. |
| Recurrent outputs | All three layers' hidden and cell arrays, plus the two clock states | Persistent pilot state, separate from environment action heads. |

### 9.1 Remove redundant command encodings without losing abilities

The current categorical action selector and independent buttons overlap. The
proposal uses one canonical request channel per semantic operation. Existing
native requests remain validated through their owners; channel existence does
not grant a new capability or let AI bypass timing/resource rules.

The initial inventory must cover:

- Jump, Sprint, Guard, Use, Release, Mount, Dismount, and Follow route.
- Primary, Secondary, Quick, Right bumper, Left bumper, and Both bumpers.
- Heal, Ward, Rune, Sneak, Vanish, Bombard, and Thrust, which cannot simply be
  discarded when removing the legacy categorical selector.

This is 21 candidate request channels for the present interface. Resolve
semantic aliases using typed capability/command descriptors, not class-name
switches. Secondary can map to an existing capability-specific command; if two
channels request the same operation, merge them before native execution so the
operation is attempted once. Their sampled policy variables must still be
recorded consistently in replay. Explicitly document incompatible requests and
the native admission order rather than insert a teacher that chooses a useful
combat opportunity for the model.

The implemented request-set adapter adds the seven semantic request bits to
AutonomousAction, merges them with native button requests, and records their
accepted receipts. The categorical field remains for compatibility with older
families and teaching actions; this family's sampled policy leaves it zero.
Teaching labels translate that field into the corresponding canonical bits.
Replacing heads must not silently remove healing, stealth, thrust, or siege behavior.
There is no Route/Wait competition with an unrelated attack: no active request
means idle for that command family, and Follow route is explicit.

For an illustrative 64-object capacity and 21 request channels, decoded policy
and value outputs would contain `4 + 21 + 2*(64+1) + 1 = 156` real values.
This counts continuous means, request logits, pointer scores, and value. It
does not fix network widths, learned pointer rank, recurrent output size, or
the number of trainable readout units. Learned exploration-scale heads, if
selected later, would add outputs.

### 9.2 Replay must describe the executed sampling procedure

Record the continuous latent samples, their distribution parameters, every
sampled request bit, both categorical pointer choices, the eligibility masks,
goal cadence, and the behavior log probability. Differentiate the same squash
and distribution used for action selection. For action-space log densities,
include the squash Jacobian; a latent-space policy-ratio formulation must
document the equivalent fixed-transform cancellation. Rejected native commands
remain sampled actions with observed rejection outcomes, not rewritten labels.

Record initial clock phases and the timing metadata needed by section 8.3.
The initial periodic gate is deterministic given model parameters and clock
state; it adds no sampled action probability. If a future controller samples
update/hold choices, preserve those choices and their behavior probabilities
and extend the estimator consistently.

Begin with fixed exploration scales as a comparison setting; learning bounded
log standard deviations is an open extension. Initialize continuous means near
zero and calibrate initial request probabilities across the new action set.
Do not assume that adding more independent channels at the old per-button
probability leaves the overall exploration rate unchanged.

## 10 Grokfast and parameter accounting

Typed training protocol 2 retains Grokfast decay 0.98 and gain 2 and uses
bias-corrected Adam as its underlying optimizer. The older independent
autonomous families retain their existing SGD convention. The typed family
clips coefficient gradients before Grokfast, seeds the first accepted average
from the first gradient, and commits all optimizer state only when the weight
candidate is accepted:

```text
first accepted batch: ema = g
later accepted batches: ema = 0.98*ema + 0.02*g
filtered = g + 2*ema
adam_mean = 0.9*adam_mean + 0.1*filtered
adam_variance = 0.999*adam_variance + 0.001*filtered*filtered
w_new = w - rate * bias_corrected_mean / (sqrt(bias_corrected_variance) + 1e-8)
```

Maintain separate weights and persistent averages for every class and every
activation group. Rejected updates cannot mutate their averages. CPU/GPU
paths, bank eviction, checkpoint/resume policy, and named copies must agree.
The rate is 0.0005, with 16 accepted updates of linear warmup for core matrices
and clock parameters. Readouts use the full rate. Core affine maps train in
centered coordinates: `gW_centered = gW - gb * conj(mean_x)` for complex rows,
with the real dot-product equivalent for gates. The feature mean is an EMA
with decay 0.95, seeded from the first accepted batch. After updating each
matrix, `b_new -= (W_new-W_old)*mean_x`. These slope/bias coordinates preserve
the original raw affine forward equation and do not normalize or discard input
phase or magnitude. Heads use ordinary Adam. Positive/negative supervised
request labels have BCE weights 1/0.125, and pure supervised batches leave
value weights and value optimizer state unchanged.

Include the two real trainable clock-period parameters per class in parameter
and Grokfast accounting. Any subsequently learned gate-shape parameters must
also be counted. Pilot clock phases belong to recurrent state, not weights.

With the selected v1 packing, the stored bank contains 31,348,842 FP32 words
per class, 219,441,894 across seven independent classes (877,767,576 weight
bytes). Counts include explicit zero padding for real-only biases in packed
GPU coefficient pairs. No class shares learned storage or receives another
class's initial coefficients. A fresh default bank uses a new random seed and
distinct class seed offsets; an explicit seed supports reproducible experiments.
Hidden/cell state is 18 KiB per pilot plus two FP32 clock phases. Optimizer
state remains per-class session state: reloading a checkpoint starts fresh
Grokfast averages, Adam moments, accepted-step counters, feature means and
replay. Adam adds two FP32-word arrays per class; feature means add one complex
value per core input column, not new learned parameters. Checkpoint weight
format, random class independence and all forward activations are unchanged.

The stored-word count above follows the selected field widths and mixed
real/complex gate layout. A complex dense P-to-Q affine map has `Q*(P+1)` complex
coefficients; real-scalar columns and real-valued gate projections must be
counted explicitly. A real-gate complex LSTM does not automatically have the
same count as a fully complex four-projection LSTM. Report unique real FP32
parameters, complex coefficients where applicable, per-class count, total
across classes, optimizer memory, replay memory, and per-decision work.

## 11 Evidence behind the activation and timing choices

The choices are hypotheses for this control task. Published results support
testing nonlinearities in feature processing and memory, and learning recurrent
timing. They do not identify a universal activation or clock for a complex LSTM.

- [Deep Complex Networks](https://arxiv.org/abs/1705.09792) found CReLU
  substantially better than modReLU and zReLU in its image-recognition
  activation comparisons. This supports a CReLU dense group, not rectifying
  raw signed flags or declaring it the best recurrent nonlinearity.
- [Complex Gated Recurrent Neural Networks](https://arxiv.org/abs/1806.08267)
  studied synthetic memory and human-motion prediction. Its synthetic
  activation comparison favored bounded radial tanh without unitary weight
  constraints and modReLU with those constraints. Its gate study also supports
  investigating real sigmoid gates derived from complex features.
- [Better than Real](https://arxiv.org/abs/1707.00070) used cardioid activations
  successfully in fully connected MRI fingerprinting networks. This motivates
  a phase-sensitive dense group; the task was supervised inverse mapping.
- [GLU Variants Improve Transformer](https://arxiv.org/abs/2002.05202) provides
  real-network evidence for smooth/gated feed-forward features. Split SiLU
  here is an extrapolation, not a replication of its architecture or result.
- [Reinforcement Learning with Complex Memories](https://arxiv.org/abs/2609.38598)
  is a September 2026 preprint with partially observable games and control.
  It motivates memory and output-readout experiments, but changes recurrent
  structure and some rollout lengths; it does not isolate our proposed
  encodings or establish an activation-only improvement.
- [Phased LSTM](https://proceedings.neurips.cc/paper_files/paper/2016/file/5bce843dd76db8c939d5323dd3e54ec9-Paper.pdf)
  learns periods for periodic time gates. It supports testing trainable timing;
  one shared gate per complex layer here is an adaptation, not a demonstrated
  improvement for this game's actor-critic.
- [Human-level performance in 3D multiplayer games with population-based reinforcement learning](https://www.arimorcos.com/static/pdfs/jaderberg_ctf.pdf),
  supplementary sections 2.1-2.2, uses fast/slow LSTMs and optimizes the slow
  period through population-based training. That outer search is distinct from
  the proposed gradient-trained periods.
- [Skip RNN](https://research.google/pubs/skip-rnn-learning-to-skip-state-updates-in-recurrent-neural-networks/)
  studies learned update/hold decisions with a straight-through gradient
  estimator. It is a reference for a later hard-skipping experiment, not a
  claim that soft gates automatically reduce computation.

## 12 Review and future validation

Implementation qualification on 19 November 2026 passed the three focused
typed-model checks, nine selected regressions, and five checkpoint/library/
regimen/logging/learning checks. The FP32 CPU/GPU forward maximum difference
was 2.38419e-6. Independent FP64 finite differences matched the GPU request,
cardioid-weight, and both clock-parameter gradients. Native integration checks
exercise canonical Rune/Sneak admission and receipts in addition to the
encoder's request eligibility and sampling checks.

An isolated native rendered run used this family on DirectCompute, completed
eight bounded exercises and eight accepted updates, saved its checkpoint, and
passed fast-forward/free-camera/resumed-rendering checks. Two representative
frames were inspected. This is execution evidence, not a useful-policy or
learned-timing benchmark. The machine-readable [qualification receipt](../out/typed-clocked-model-20261119/result.json)
links the selected checks, render receipt, and cleanup inventory.

For later revisions, review changes in this order before revising widths:

1. Confirm each named field's meaning, visibility, units, missingness, and
   eligibility source against the complete crosswalk.
2. Review the terrain axis convention and the smooth correction, including
   flat support and missing-support cases.
3. Review the canonical request set and alias/admission behavior so every
   currently usable action remains available.
4. Propose feature scales, timer observation rules, categorical widths, identity
   code count, object capacity, dense activation group sizes, and layer sizes.
5. Select clock bounds, initial periods, gate windows/leak, phase reset rules,
   and replay lengths. Check serial-core reaction latency before treating
   slower clocks as useful memory.
6. Establish a practical GPU/replay memory budget and only then choose widths.

Future mathematical checks must cover pool inversion, zero capacity, depleted
versus absent pools, angle wrapping, signed flags, zero/negative terrain
heights, blocked versus missing support, timer reset/cancel/extension, stale
contacts, and finite gradients at the origin. Check derivatives against finite
differences away from nondifferentiable points and compare CPU/GPU results.
Radial tanh has a smooth zero limit. For cardioid at zero, specify the chosen
subgradient or smooth regularization and test that convention explicitly;
do not demand a unique derivative where the unregularized function lacks one.

Clock checks must cover noninteger and bounded periods, wrap/corner gradient
conventions, openings on the sampled decision grid, exact k=0 holds of hidden
and cell arrays, CPU/GPU agreement, replay phase reconstruction, and identical
timing under fast-forward. Cover all three layers and independent class clocks,
including pilot reset, possession, checkpoint/copy behavior, and meaningful
updates within the learning window.

Future integration checks must cover all request channels and receipts,
disallowed commands, simultaneous requests, pointer masks, exact lifetime
binding, new checkpoint rejection of old schemas, all-class isolation, and
replay likelihood consistency. Inspect actual rendered decisions and record
physical-device/audio evidence separately when those are tested.

Train comparisons with multiple seeds, fixed native scenarios, matched
simulation experience, recorded update counts and wall time, then evaluate
Frozen on held-out scenarios. Measure moving-target accuracy, duels, resource
use, navigation, objective outcomes, and memory through occlusion. Observe
activation saturation, dead units, gate retention, gradient clipping, policy
entropy, and rejected update rates. A maximum score on one static target is
not sufficient qualification.

Use ablations to distinguish the input schema, serial graph, mixed dense
activations, recurrent activation/gates, learned clocks, and output redesign.
Compare fixed and learned timing with the same three-LSTM/four-dense graph;
record reaction latency and effective update counts as well as throughput.
Keep Grokfast fixed within each comparison, and give promising candidates equal learning
rate/initialization tuning budgets. An eventual fully redesigned model can
combine them after their individual effects are understood.

## 13 Current source owners

| Subject | Owning source or contract |
| --- | --- |
| Current AI behavior and independent Grokfast baseline | [COMBAT_AI.md](COMBAT_AI.md) |
| Simulation authority and command admission | [SIMULATION.md](SIMULATION.md) |
| Physical points, tangent vectors, and native distances | [GEOMETRY.md](GEOMETRY.md) |
| Pool limits, speed capacities, and cost-related actor values | [ACTOR_VALUES.md](ACTOR_VALUES.md) |
| Observation transport and pilot recurrent storage | [autonomous_policy.hpp](../src/ai/autonomous_policy.hpp) |
| Typed schema, fixed feature transforms and inspector descriptors | [typed_observation.hpp](../src/ai/typed_observation.hpp), [typed_observation.cpp](../src/ai/typed_observation.cpp) |
| Selected graph, initialization, clocks and action distributions | [typed_policy.hpp](../src/ai/typed_policy.hpp), [typed_policy.cpp](../src/ai/typed_policy.cpp) |
| Mixed activation functions and analytic derivatives | [typed_activations.hpp](../src/ai/typed_activations.hpp) |
| Native typed body facts and timer/resource provenance | [typed_observation.cpp](../src/sim/typed_observation.cpp) |
| Body measurements, ability data, and accepted requests | [autonomous_embodiment.cpp](../src/sim/autonomous_embodiment.cpp) |
| Object knowledge, identities, and public context | [autonomous_objectives.cpp](../src/sim/autonomous_objectives.cpp) |
| Walking support admission | [walking.cpp](../src/sim/walking.cpp) |
| Direct native segment validation | [objects.cpp](../src/sim/objects.cpp) |
| GPU forward and replay math | [typed_gpu_shaders.hpp](../src/app/typed_gpu_shaders.hpp), [typed_gpu_training_shaders.hpp](../src/app/typed_gpu_training_shaders.hpp) |

This document records the selected new family and its design rationale.
COMBAT_AI.md describes its runtime contract. Qualification receipts belong
under `out/typed-clocked-model-20261119`; passing integration checks does not
establish improved learning or gameplay competence.
