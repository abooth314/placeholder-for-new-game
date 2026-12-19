# Simulation, identities and control

[Swimming and breath](SWIMMING.md) defines native water locomotion, deep-water
fall cancellation, gradual breath recovery and the single complex AI water input.

One World owns gameplay. It runs at exactly 1/30 s per step, independently of
render quality. The application clamps raw wall delta to 0.1 s, accumulated
backlog to 0.4 s and catch-up to 12 steps per rendered frame. The AI Test Cell
raises the catch-up budget as needed for its selectable speeds up to 20×.
Profiles report clamped wall time and dropped backlog steps. Speed scales
accumulated time. Pause drops accumulated backlog.

Press **F8** in a running session to suspend battlefield rendering, audio and frame pacing
while the simulation advances as fast as it can. Learning and checkpointing
continue. A status screen and the window title update about once a second
with ticks per second, simulated time since the toggle, and completed updates
per second while learning. The window still receives the toggle and
close events, including once a match finishes. Press **F8** again to restore
presentation and the previous speed and pause settings.

Fast-forward skips sound events, aim previews, ragdoll motion, and spent
projectile visuals. It still tracks live projectiles, the position and age of
each death, and all native movement, combat, and match objectives. Corpses
created during fast-forward use the simple death pose if still visible on resume.

Ordering in each step:

1. Clear last step's event stream; expire visual effects; rebuild fallen keeps
   whose 32-second timer has elapsed; consider round-robin reinforcements.
2. Expire actor value modifiers and rebuild spatial candidates. Plan each company
   on a staggered 23-tick cadence or immediately after invalidation. Resume queued autonomous routes within
   the native per-tick work allowance. Actor plans recur after 12–16 ticks.
3. Sample adaptive combat inputs, decrement cooldowns, accept the latest controller intent,
   plan AI/Lua if due, enqueue its final route intent, and commit legal surface
   movement in RefId order.
4. Rebuild spatial candidates from moved positions. Refresh awareness and
   Aegis recipients. Check armed runes against hostile footing, then resolve
   native attacks in RefId order and advance
   projectiles and impacts. Earlier lethal hits prevent that victim attacking
   later in this phase.
5. Destroy dead actors' storage, prune companies and clear dead possession.
   Update outpost occupation before resolving a pending respawn. Events are
   available to presentation until the next step.

Public user requests are validated on the application thread between steps.
Spawns, diplomacy, possession, base-value/modifier requests and debug damage
commit at that boundary and are observable by the next render. Movement intents
execute on the next fixed step. Lua decisions commit only after a successful
bounded policy call, in that actor's planning phase. Missing or failed ordinary
[bot policies](BOT_POLICIES.md) issue idle controls and never enable the legacy
native tactical fallback. There are no callbacks for each projectile/hit.

Repeated static surface advances, indoor classification and structure sight
traces can reuse bounded, value-only results. Keys contain exact native point
bits and every admission parameter, including body radius, movement budget,
steep-descent permission and the full ignored sight identity. World epoch and
geometry revision separate replacement worlds, moved props and enabled/ruined
structures. No coordinates are quantized. Each thread retains at most 2,048
surface advances, 2,048 complete walking admissions, 2,048 indoor results and
8,192 structure sight results. Calls supplying an explicit candidate list retain
their own complete calculation. Cached walking admission returns its exact
static-clearance proof with the point; the live body sweep remains separate.

Live body sweeps, concealment, current controller admission and movement
commitment still run on every attempt. Static-query counters count calculations
actually performed; cached reuse changes no replay digest or simulation clock.
The diagnostic environment switches `CURVED_DISABLE_SURFACE_MOVE_CACHE`,
`CURVED_DISABLE_INDOOR_CACHE` and `CURVED_DISABLE_STRUCTURE_SIGHT_CACHE` disable
these three cache groups independently; the surface switch covers both advances
and complete walking admissions. The original terrain movement opt-out also
bypasses both surface caches so it continues forcing fresh terrain work.

For parallel terrain visibility, each participating World owns its helpers.
They only evaluate static terrain rays. The simulation joins them before
the match thread exits. This avoids trying to join threads from a Windows
thread-local destructor. Use `CURVED_SERIAL_TERRAIN_SIGHT=1` to compare the
same match with the caller tracing all rays.

BaseIds are stable namespaced definition strings. RefIds are independent live
instance identities, monotonically allocated within a world and prefixed by
its epoch. A Handle contains RefId, generation and epoch; RefId lookup resolves
through the owning storage map. It contains no public vector index or pointer.
Living body hit geometry and the matching rendered pose derive breathing
phase from the low 32-bit spawn serial. Earlier worlds loaded by this process
cannot shift an otherwise identical attack by changing its epoch.
Slot reuse advances generation. Another world's handle, a dead actor and a stale
RefId all fail validation. Death makes the actor unaddressable immediately,
before its slot is reclaimed at cleanup. Keeps retain their RefId throughout
collapse and rebuilding. A fallen sandbox keep swaps its upper structure for
solid broken masonry where the map authors ruins. The cellar and foundation
remain in place. After 32 simulation seconds the keep rebuilds when its
standing geometry is clear of live bodies.

Rigged humanoids become articulated corpses on death. The ragdoll starts from
the current native pose and carries the body's incoming momentum. Joint
constraints and swept contacts with terrain and structures settle the head,
torso and limbs. Resting bodies sleep and can wake if their support changes.
Presentation blends the last living pose into a visible collapse, then into
the settling ragdoll over 1.05 seconds. The player's camera shows the fallen
body in third person for 1.25 seconds before a battleground's automatic
graveyard view or a freshly respawned body takes over. Gameplay input is
suppressed during that camera hold. The match still owns resurrection waves.

Placed animals use native actor identities, health and body contacts. Hollow
Moor's bats fly above the ground and its spiders crawl along terrain and crypt
floors. Tethered and stable horses move within their local habitats. Aimed
weapons can hit neutral animals. Animals stay out of army targeting, company
membership, army population limits and kill scores. Each death publishes a
species-specific sound and a corpse with a native landing point. A habitat
respawns its animal at full health under a new identity after 35 seconds for
bats, 45 for spiders and 60 for horses. Occupied sites wait for clearance.

Faction, controller, selected actor and attack target are distinct identities.
Each actor has independent health, morale, targets, equipment and modifiers even
when it shares a BaseId. Composition uses move/melee/projectile/heal/siege/guard
capabilities, attack primitives and authored formation depth, not unit names.
Living units recover 2% of maximum health per second by default once five
seconds pass without damage to their health. A fully absorbed hit preserves
the recovery timer. Mechanical units such as the Catapult do not regenerate.

Each faction scores one kill when its damage kills a hostile actor. Watch,
character mode and the tactical map read the same totals. Equal positive
leaders share the highlight. The totals start over with a new battlefield.

## Combat state

Native damageable props use `configure_prop_health` and `damage_prop`. Hostile
projectile and melee contacts enter the same committed structure-damage path as
fortresses. The object identity remains stable, friendly damage is rejected, and
zero health disables its colliders/supports. A match owner can observe health to
apply its gate rule exactly once; presentation does not decide the breach.

Mechanical siege actors can opt into native boarding with `configure_vehicle`.
`board_vehicle` validates live identities, faction, distance, occupancy and the
passenger's state. The living passenger keeps its identity while the driver uses
the vehicle's ordinary movement and weapon commands. `leave_vehicle` admits a
clear supported exit. A destroyed vehicle releases its passenger through the
native airborne path. `attach_actor` connects an independently controllable
mechanical weapon station to a friendly vehicle or kinematic prop through a
bounded native frame offset. Nested attachments are rejected; losing the parent
ejects a living passenger before retiring the station. `configure_vehicle` can
enable a launcher capability; `launch_vehicle_passenger` uses the same native
exit and flight commands. Seated passengers and attached stations cannot use
independent relocation commands. `launch_actor` accepts a finite bounded physical tangent,
retains launch momentum through swept flight, and can equip a one-flight landing
harness. Its slow descent and landing exemption expire on contact.

Each living actor's combat flag follows hostile contact and committed
attacks. A committed melee swing or released projectile with a native
contact forecast against a hostile puts both actors in combat for one second.
The projectile forecast checks the first contact within .85 seconds. A new
mount request also checks for a validated incoming projectile already in
flight. A prepared weapon and an ordinary selected target leave the flag alone.

Confirmed hits, including physical blocks, full absorption and applied hostile
control, extend the recipient's and live attacker's deadline to five seconds
from contact. Damage with a valid hostile faction can flag the recipient by itself.
Hitting a hostile keep flags the attacking actor. A repeat event extends the
deadline and preserves the continuous duration. Effective healing, protection or other direct assistance to an
engaged ally can bring the helper into combat with the ally's existing
deadline. Passing the existing deadline prevents support from extending combat
on its own. Time outside combat starts at zero on spawn and begins again
when combat expires. Possessed and spectated
characters show **In combat** in the character HUD while the flag is active.

## Arena rounds

Every Arena game mode uses the same native match rules. A round opens with the
configured number of fighter slots per team. A death spends one life from that
slot, including the opening body. A remaining or unlimited life admits a fresh
body at the team's deployment after the respawn delay. Pending respawns keep
their teams in contention. A local player in a limited-lives round controls one
slot and rejoins that slot after respawn. The next round redeploys active players
in their selected roles when the new roster allows it.

**Randomize team spawns** shuffles the map's existing deployment sites at the
start of each Arena round. Each team gets a distinct site for its opening
lineup and respawns. A fresh match draws a new spawn seed independently of the
terrain seed.

Training Globe uses a closed spherical ground surface with a 20.5 m curvature
radius. Its five sites form a triangular bipyramid, with an opposing pair and
three evenly spaced sites around the perpendicular great circle. Opening
formations center on the assigned native site even on the far hemisphere.

A hostile kill awards the configured kill points to the killer's team. Every
fighter death awards the configured death points to the fighter's own team.
Each value can be positive, zero or negative. At the end of a tick, reaching
the score target takes precedence, followed by elimination with limited lives,
then the round timer. The highest score wins on time or score. Elimination can
award the win to the last team standing or to the highest score. Tied leaders
draw. Simultaneous elimination also draws under the last-team-standing rule.

Rounds reset bodies, scores and fighter lives. The team with the most round
wins takes a finite match. Tied standings draw. A finite match freezes on its
last round and offers a replay or return to the Arena lobby. Time, lives,
round count and score target each support Unlimited (`-1` in the profile).

Waypost Commons is the medium Arena objective map: a 94 m native ground radius
at default geometry, with Orchard, Quarry and Watch capture yards. Domination
defaults to 12 fighters per active team, unlimited lives, a five-second respawn,
150 points to win each repeating round, and a ten-minute fallback timer. Kills give zero
points in this preset. Every uncontested held post scores one point every two
seconds. All existing Arena team, roster, spawn, model and round controls apply.

A grounded, visible, unmounted field fighter inside a post's seven-metre radius
can capture it after six continuous uncontested seconds. Mount casting, riding,
stealth, airborne bodies, disabled actors, and siege chassis cannot capture or
contest. Multiple eligible teams interrupt progress. A hostile assault suspends
the owner's scoring until the yard is clear or ownership changes. Ownership
persists when a post is empty. Each round clears ownership and capture progress.
Scripted fighters use validated mount casts on long approaches and dismount near
their yards. Learn and Frozen fighters choose those actions themselves. Native
orders distribute fighters among posts and allow local combat movement.

Companies use local allied/enemy strength, morale, formation depth and support
positions. A ratio below 0.58 causes retreat toward supporting allies or home.
On expanded maps, some companies press enemy keeps while others scout a series
of outdoor and interior destinations. They start at different staging positions,
remember recent visits and avoid choosing the same site as another company.
Idle companies also patrol at peace. Companies under pressure interrupt
patrols to fight or withdraw, then resume. Flanking companies keep a lateral
approach for several seconds and can choose a bridge away from the direct line
of advance. Ranged and healing units prefer distance, melee closes, and siege
can attack a keep in reach. Lua guard/flank/hold uses the same native route owner.
Close-range ranged retreats probe support around the projected destination height.
This keeps an engine retreating across a bridge on its deck above the bank or water.

Common body sizes build route topology during world creation. Route requests
share a bounded queue and one resumable connector/A* search. Each step starts
up to eight direct admissions, visits up to 14,000 connector/frontier work items
and spends up to 220 work units on search sweeps, weighted by length. Candidate
routes validate their native segments before use, and direct admissions can
continue while a search waits for its next slice. An actor
waiting for a search can still fight. Exhausting a tick's allowance defers
work; only exhausted reachability or invalid admission reports failure. Close
requests can keep an existing route while moving. Keep destruction and
rebuilding invalidate support and edge verdicts. Newly enabled rubble floors
need fresh graph samples. Explicit native route requests keep synchronous
exact endpoints.
An exhausted search on an expanded map or a custom terrain layout retries with
connectors from different approach directions before recording a failure.
Scouting companies share a terrain route and follow short legs; exact body
clearance, floors and geometry still belong to individual navigation. Up to
two new company terrain routes are computed per tick. A reinforcement wave
spreads across five ticks. Recruits assemble with room between members, then
leave when three have arrived or their rally expires. A threat can interrupt
assembly. Assault companies retain a keep objective until it falls or diplomacy
changes. Scouts favor unvisited sites, including the crypt for infantry.

Tactical sight uses native terrain volume and solid geometry. An AI actor
selects from a bounded shortlist of visible opponents. Company threats must be
seen by a member. A pursuit with no route or a long detour is discarded for
three seconds; assigned patrol and assault routes can still be long. Persistently
blocked actors try a supported passing place. Local shortcuts and detours share
a per-step check budget. A tread blocked during a step can backtrack to the last
supported footing under the normal sweep and movement budget. If it loses that
footing, gravity owns the unsupported body.

Team chat is a match-local native message stream. A live actor can post up to
160 bytes of printable UTF-8. Players can send consecutive lines immediately.
Automated speakers can post once per 1.5 simulation seconds. The world retains
64 lines per faction, separate from public objective notices. Incoming warnings
are applied independently of chat delivery.
Enter opens the shared composer while possessed. Enter sends and Escape
closes it. Typing captures character controls while the battle clock runs.
The most recent interpretation appears in the upper-left notice area and
fades out after six seconds.
The pre-game LAN lobby has its own transport.

Coppermere, Rimegate and Timberline map chat's site IDs to native positions.
Every accepted human or bot line can go to the local frozen chat model. A
bounded asynchronous worker reads the last six same-team messages, recent
reports and nearby visible teammate cues. The simulation validates the
returned team, site, actor and report revision before publishing a short-lived
signal. A correction or withdrawal applies to the author's report on that
team. Other reports and native sightings stay independent. Map changes end
the previous world's pending work. Local JSONL logs retain all accepted
lines, and a separate human-only stream preserves context and the
interpretation for later labeling.

Each autonomous field soldier can weigh a report or request during its
staggered tactical update. Nearby combat, an active claim, critical flag
duties and contested assignments take precedence. A quiet friendly post
keeps enough defenders and considers whether its healer is needed. Bots
weigh typed role fit, travel time, health, report age, corroboration and
allies already responding. A stable per-soldier preference and commitment
interval give different soldiers different thresholds. An expired,
withdrawn or inaccessible response yields to the latest native assignment
or another eligible call. The native movement, healing, combat and
objective rules still admit and execute the chosen action. Coppermere's
scouts retain their native warning and relief system for sessions without
the model. Setup and checkpoint selection are in the team-chat trainer
README.

Diplomacy is outgoing: -1 enemy, 0 neutral, +1 ally. Self is always allied.
Neutral actors neither attack nor support and do not automatically retaliate.
Asymmetric allies are allowed. Edits immediately invalidate incompatible attack
and guard targets and cached plans. Attacks/heals recheck eligibility when used;
every projectile impact rechecks its launch faction's current outgoing relation,
even when its source actor has died. No retrospective undo of applied damage.

Possession transfers one compatible actor to Player. AI/Lua stops issuing that
actor's intents; the native body, faction, squad, values, equipment, cooldowns
and lifecycle continue. Movement is relative to the orbit camera's local frame.
Hold Shift or the possessed controller's left stick button to sprint. Grounded
forward or sideways movement can spend stamina for a speed boost; moving back,
standing still, blocked movement and airtime do not spend it. Empty pools
fall back to ordinary movement and regain a reserve before another sprint.
Left mouse or the ability action uses its data-defined attack/heal/siege
capability, with native range, targets and cooldown. Release returns that same
instance to AI and schedules a fresh plan. Character mode retains its role and
faction after death and requests a fresh body after five simulation seconds,
reserving capacity from automatic reinforcements while pending. The
view holds on the fallen body during the countdown. The player's view preference
survives respawns, possession changes and watching the war. Moving
to another body updates an active character session; voluntary release, Watch,
map replacement end it. Free flight is a spectator control and is unavailable
while possessed or waiting for character respawn. Direct possession from Watch does not
implicitly start respawning. God/immortal console toggles are explicit native
properties; ordinary possession grants none. Buildings cannot be possessed.
Keyboard and SDL gamepad inputs feed these same commands. Gamepad
sticks use a radial dead zone and bounded direction; buttons supply semantic
actions, and a trigger uses the existing primary capability. Menu/text/rebinding
capture, window focus loss and unplugging suppress gameplay input. The shared
Controls settings page is available from the title and session menus. It edits
the existing keyboard action bindings and stores independent mouse and controller
look/aim sensitivities from 0.25x to 3.00x; 1.00x preserves the original camera
response. These multipliers affect both camera axes during manual look, including
character aim and free camera. Keyboard turning and zoom are unchanged. Mouse and
controller button mappings remain fixed. Virtual-device tests qualify delivery;
physical controllers still need separate verification.

Possessed RT, left mouse and the ability key use the actor's weapon along its
look yaw and pitch. The sword winds up for 160 ms, crosses through a timed
stroke and returns to its ready pose at the end of recovery. One attack press
can wait up to 100 ms for readiness. A clean hit shortens the recovery. A
forward grounded sprint plus attack spends 9 stamina on a narrow thrust
with a physical step during wind-up and a longer recovery on a miss. Each
stroke sweeps several poses per tick against bodies, shields and the world,
and applies at most one contact. Alternating slashes and overhead strikes
prefer a centered body contact when the same target intersects an earlier
part of the stroke. Aimed thrusts extend along the native look ray.
Terrain, shields and intervening bodies can intercept the stroke.

For a possessed melee fighter the orbit camera points toward a fixed
crossing on the unobstructed eye ray at weapon range. Acquiring a target
does not pull the camera toward it. The command supplies the signed
parallax angle. The simulation reconstructs the sight line after movement
in the local tangent frame and aims the physical stroke through the first
contact along the centered ray. The ordinary reach, timing, shield and
terrain tests still apply. An off-centre part of the sweep can hit an
intervening obstacle. First person uses the eye ray directly.

A second AI swordsman approaching along an
ally's occupied attack lane looks for a supported side approach.

Secondary raises the shield in about 130 ms. Both the passive side shield
and raised front shield intercept a blade or arrow that reaches the front
face before the body. The raised shield protects the torso. A sufficiently
high blade that passes the rim can contact the exposed head. Each physical
block spends 0.90 stamina per point of damage stopped after armor and
absorption. A hit fully absorbed by Ward or Aegis costs zero stamina.
The first catch within 120 ms of a full raise spends one quarter of the
normal block cost and adds 320 ms to an opposing blade's recovery. Empty
stamina buckles the shield for 560 ms. AI shield bearers respond to nearby
wind-ups and incoming arrows in their forward view with clear sight. An arrow
can prompt a raise at the shield's existing heading. Actors turn at up to 270
degrees per second, or 165 while guarding. Magic and siege pass through shields.

Archers can release after 170 ms for a weaker, slower shot. Full draw takes
400 ms and launches the core bow at 38 m/s for 20 base pierce damage. A new draw
can start 200 ms after release at the default cooldown multiplier. Secondary
zooms while drawing. AI archers favor exposed targets
and can step sideways when an ally blocks their shot.
Bow arcs continue to contact or the native geometry boundary. The authored
reach controls targeted attack admission. Catapults brace while holding primary
and load in 520 ms. Release sends the stone along the previewed arc. The
preview uses the projectile sweep against bodies, terrain and solids.
If its first contact or flight endpoint is within the authored 8 m ground
distance minimum, the stone stays loaded. Adjust aim and press and release
again. Targeted AI and native orders prepare and release automatically.

A flying stone damages an actor on direct contact. The impact can also damage
structures within its authored footprint. A landed stone retains momentum,
rolls down native grades, and loses speed to friction and contacts. Body pushes
use the shared support and clearance queries. Below 3.5 m/s a roll deals no
direct damage. From 3.5 to 8 m/s it can
wound a hostile down to one health. Faster rolling impacts can kill. The
impact can damage each actor once. A stone remains for five seconds at rest
within a fourteen-second post-impact lifetime.

## Outposts and deployment

Companies alternate between area patrols, castle assaults and orders to claim
or raid occupiable structures. Most outpost orders favor sites near the company
and its safe reinforcement points, with a preference for nearby vacant sites.
Expedition orders can cross the map. A company with infantry gains control after holding its assigned site clear of
enemies for 1.5 seconds. An owner loses a site when its garrison is eliminated
or when its defenders leave the area under attack. A quiet site tolerates a
brief gap in coverage. Hostile occupants can take a cleared site after the
same hold period.

Garrison members rotate among available interior posts and local patrol routes.
Archers prefer elevated lookouts and reach them through the same native stairs
and landings as other routes. Siege crews patrol outside and join mobile combat
companies. Guards who see a nearby company member take damage become alert.
Sentries can fight from their posts. Outdoor guards can check a report inside
the perimeter when they have enough support.

Walk near a station and press **Activate** to use it. The sandbox defaults to
**B** (gamepad **X** or **Square**). Press it again to leave.
A station holds one actor, with a supported approach
that keeps the actor on the floor during the animation. Seating, meals, drinks,
beds, ledgers, forges, hearths, shrines and supply stations use the same system.
Normal departures play their own animations. A sighted enemy within 12 metres,
damage, or a movement or combat input can interrupt activity immediately, freeing
the station and allowing the actor to respond.

The sandbox's **Population limit per team** applies to opening armies, new
deployments and reinforcements. At zero, a restarted battlefield starts with
no soldiers. Lowering the limit leaves existing soldiers in play.

Reinforcement waves prioritize each faction's deficit against its quota and
refill garrisons up to their authored strength. Castles deploy units outside
the walls, including while ruined. Safe owned outposts
can deploy both AI and player characters. Mutual allies can share safe sites and
send nearby relief companies. Each site retains a single owner. A besieged castle
sends new arrivals to safe outposts when available. A contested outpost may receive relief
from another deployment point. Respawns reuse the chosen site while it remains
safe and available to their faction, then use the current deployment rules.

## Class abilities

The three extra slots default to keyboard **1**, **2**, and **3**. Possessed
controller users tap RB or LB, or press the two together for the third slot.
The shared character HUD shows each slot, its binding and its cooldown. Hover a
slot for the authored description, cost and timing; hold the rebindable HUD
cursor key (Left Alt by default) to release the pointer while controlling a
character. Clicking a slot requests the same fixed-step action as its bound key.
Accepted actions spend their class resource and start the authored cooldown.
An active personal damage-absorption Ward is shown as a striped overlay on the
health bar, with its remaining amount and an overflow marker. Directional Aegis
protection is not treated as unconditional personal absorption.

| Class | 1 / RB | 2 / LB | 3 / RB + LB |
| --- | --- | --- | --- |
| Swordsman | Shield Bash interrupts an active wind-up on a close hostile | Intervene moves to clear footing by an aimed ally and raises the shield | Rallying Cry restores nearby allies' Stamina |
| Archer | Concussive Shot primes a weaker arrow that slows on a body impact | Disengage starts a backward leap using native flight and collision | Camouflage conceals the Archer at normal walk speed |
| Infiltrator | Wound Poison primes a blade hit with a healing absorb | Shadowstep takes a clear path to a nearby hostile's flank after reveal | Sap dazes an unaware enemy until damage or expiry |
| Oathkeeper | Consecration pulses damage on the cast support | Blessing of Sacrifice transfers a bounded share of an ally's damage | Word of Glory spends a charge earned by hitting the caster's Judged target |
| Cleric | Renew heals an ally in pulses | Prayer of Mending heals on health damage and passes remaining charges to a nearby ally | Purify removes one harmful effect |
| Arcanist | Frost Nova stops nearby targets from moving or jumping | Blink relocates along aim to clear supported footing | Detonate Rune uses the native burst of an aimed, armed rune |

Camouflage requires being out of combat and three seconds without a shot or
health damage. It lasts up to 20 seconds. Ordinary observers can detect the actor through the
same awareness rules as Sneak. Shooting, taking health damage, sprinting,
jumping, or taking the flag ends concealment and starts the cooldown.
Physical collisions can still hit a hidden actor. Regular Sneak uses 75%
walk speed.

Arcane Bolt requires a 200 ms hold. Releasing then costs 18 mana and deals
17.5 base arcane damage. Holding up to 900 ms scales the bolt's damage, speed
and size. At full charge it costs 31.5 mana and deals about 32.4 base damage,
roughly 6% more damage per mana. Mana limits the charge applied on release.
The 162-mana pool covers nine minimum-charge bolts or five full charges
before recovery. Mana recovers at 6.5/s at full rate and pauses while the
attack is held. Bolt recovery is 2.1 s.
An Arcanist holds Secondary to preview a proximity rune on the ground or a
structure floor within 16 m. Release places it for 24 mana at the current aim.
The native aim trace stops at the first solid. The player can place the center
on reachable footing regardless of the surrounding footprint's grade or room.
Placement arms after 0.7 s and expires 75 s after casting.
Each caster can maintain one rune. A successful recast replaces their previous
rune, and a rune stays active after possession changes or caster death.
Destroying its supporting floor removes the rune.

Grounded hostile feet inside the 3 m inner ring on its support detonate the
rune. The outer ring marks the 4 m blast radius. Both measure distance on the
native ground plane. The burst applies arcane damage to the trigger and
falloff damage to other hostiles in clear sight within the outer ring and
within 4 m vertically. Eligibility uses current outgoing diplomacy. AI rune
choices use the native footing trace and check room for the trigger footprint.

The Cleric's primary Radiance heals a wounded ally for 22 base health or
launches a 10-damage bolt at an aimed hostile. Both use 15 mana, 15 m cast
range and 2.4 s recovery. Selection favors aim alignment. The hostile preview
and cast check the first collision from the staff gem. AI prefers healing a
wounded ally and can fire when its company is healthy. Clerics seek positions
behind nearby melee allies and back away from close threats.
Allied mechanical units are ineligible for healing. A hostile mechanical unit
can still take damage from the bolt.

Secondary casts Ward instantly on a visible ally in aim within 15 m. With no
ally in aim, it shields the Cleric. Ward absorbs up to 27.5 hostile damage
after armor and Aegis for six seconds. Excess damage hits health when it breaks.
It costs 18.75 mana and recovers in four seconds. Each recipient can receive a
new Ward eight seconds after the previous cast. AI can ward an ally or itself
when it sees a hostile winding up a melee attack against that recipient.

The playable Oathkeeper attacks with a hammer. Secondary casts Judgment at the
first enemy on the aim ray within 10 m. Terrain, structures and intervening
allies stop the cast. Judgment costs 18 mana, deals 16 base arcane damage, and
reduces a survivor's movement speed by 35% for three seconds. Repeat hits
refresh the slow. A successful cast starts a seven-second Secondary cooldown.
The native bot policy uses it to close on a visible enemy outside hammer reach.

Shield bearers with the Aegis capability, such as Castellan Halvek, can form
Aegis for 24 mana. It protects the
two closest eligible allies behind the shield within 3.5 m and clear sight.
It has a shared pool of 52 and lasts up to four seconds. The same pool absorbs
frontal hits that meet the bearer's raised shield. The incoming attack
direction determines frontal eligibility. The bearer moves at a walk.
Breaking or releasing the shield ends Aegis. After 2.6 s recovery a fresh
raise can form the ward. AI can raise it during a covered advance.

An Infiltrator alternates thrusts between two blades, with one hit per primary
stroke. Tap Secondary to toggle Sneak. Crouching moves at 75% speed
and reduces footstep range. Sprinting, jumping, striking, or taking health
damage breaks Sneak. Leaving Sneak starts a 1.1-second re-entry cooldown.
Ordinary Sneak cannot be entered while the native combat flag is active.
An earned surprise-kill Vanish is the sole combat re-entry exception and lets
the Infiltrator re-enter as soon as the weapon recovers. It is consumed once;
leaving that Sneak still requires combat to end before another ordinary entry.
Both AI and possessed observers have independent
awareness. In Timberline Gulch, Rimegate Valley, and Coppermere, opposing
field fighters glimpse a sneaking enemy immediately within 5.5 m and about
75° to either side of their facing, or within 1.35 m from any direction.
Both cases require a clear native sightline to the crouched body. A glimpse
makes the silhouette targetable only to that observer while the geometry
holds. A possessed observer hears a positional cue on acquisition. The
sandbox and battleground NPC guards build visual suspicion over time based
on range, facing, and motion.
An ally sees the crouched silhouette immediately. Enemy overhead names and
resource bars stay hidden throughout Sneak, including while its shimmer is
visible. Ordinary overhead labels use the actor's chat name and a clear
camera sightline. Aim assistance, selection and map markers honor awareness.
The Sneak indicator shows Hidden, Enemy searching when a visible enemy has a
recent contact, Near detection within the extra 1.5 m of a visible
opponent's frontal cone, or Spotted when an enemy can target the silhouette.
It points toward the closest visible enemy in the reported state and counts
simultaneous spotters. Native weapon and rune collisions can still hit a
concealed body. Footsteps and guard alerts can send enemies to a last known
position. After losing sight, suspicion fades and old contacts expire after
3.2 s. A body hit from Sneak on a target
that has yet to see the Infiltrator deals three times the blade's 30 base damage.

Each actor's `stealth.detectability` value scales suspicion gain and hearing
range during Sneak. It defaults to 1. In battleground fighter encounters, the
square root of the factor scales frontal detection and its warning distance
up to double the default reveal distance. The all-direction range can shrink
with the factor and is capped at its default of 1.35 m. Zero suppresses
passive discovery. Direct reveals, guard memory and ally warnings still use
the normal awareness rules.

Landing a damaging surprise hit starts a three-second window to kill that
target. A kill before the window closes lets the Infiltrator re-enter Sneak
after weapon recovery and lose confirmed tracking. The Infiltrator has a
second to break sight before witnesses can pick up the trail again. The reset is spent on the next successful entry into
Sneak. AI gives the wounded target priority while the window is open and uses
the reset to reposition before attacking again. When picking an approach, AI
Infiltrators favor nearby exposed ranged or support units and make a wider
detour around a target's front.

Input capture or possession loss cancels any manually held draw, load or
charge. The weapon and world publish the contact timing and position for
recoil, sound, sparks and combat text. Presentation reads those outcomes.

The reticle stays at the center of the screen and brightens red for a hostile
in the aim path, amber for an intercepting shield and green for a valid heal.
A separate marker shows the projected target contact or selected recipient.
Bow and bolt previews use the same sweep as the released shot at the current
draw or charge. A blue diamond marks an ally in aim who can receive Ward. A
violet diamond marks an available rune placement. The siege arc retains its
minimum-range cue.
Right-stick movement or a new trigger press enables controller shot correction. The
solver considers up to four visible hostiles near the aim direction and
extrapolates their measured movement over a short flight interval. It uses
the actual launch speed, arc, and bow or bolt momentum inherited from the
shooter. A shot that would reach the predicted body keeps its original aim.

The correction is limited to about 4.5 degrees and requires a clear sweep to
the intended body. The target marker shows the predicted intercept while the
camera follows the player's look input. Mouse or keyboard aim, input
capture, possession changes and controller unplugging clear the correction.

The Arcanist's aim trace and bolt launch start at the native staff crystal.
The bolt aims toward a point 14 m along the caster's sight line before any
controller correction. If cover separates the caster from the staff tip, the
cast fails before spending mana. Mend's visual link begins at the Cleric's
crosier gem after the native heal has been admitted.

An arrow retains its hit point and shaft orientation in the frame of a
struck body part, shield or solid. It follows moving limbs and keeps its body
attachment when a humanoid becomes a ragdoll. An arrow that exhausts its flight
in open air or loses its attachment falls under gravity and can settle against
terrain, a solid or a body. The
spent fall updates only the shaft's pose and attachment.

## Combat matchups

Multiply native attack damage by the attacker damage multiplier, the matchup
below and the target's damage-taken multiplier. Splash still applies falloff,
diplomacy and cover. Keeps use fortified armor and the attack's building
multiplier. Healing, fall damage and explicit console health edits retain their
own lifecycle rules. An in-flight projectile keeps its launch damage/type and
uses the target's live armor on impact.

| Damage | Unarmored | Light | Medium | Heavy | Fortified |
| --- | ---: | ---: | ---: | ---: | ---: |
| Normal | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 |
| Blade | 1.10 | 1.00 | 1.25 | .85 | .55 |
| Pierce | 1.25 | 1.35 | .80 | .75 | .55 |
| Siege | 1.00 | .85 | .90 | 1.15 | 1.75 |
| Arcane | 1.00 | 1.00 | .90 | 1.30 | .60 |

Sword strikes are blade, arrows pierce, catapult stones are siege and bolts
and runes are arcane. Swordsmen and Oathkeepers are heavy, Infiltrators are light,
archers and clerics are light, arcanists are unarmored, and catapults are
fortified. Attack sounds play at launch/swing and contact has its own cue for
the struck armor. Ground and missed magic dissipations use attack-specific cues.

## Character controls and budgets

### Riding

The six playable humanoid roles have an authored class mount. **Z** by default,
controller D-pad Right, or the mount portrait in the shared character ability
bar requests mounting or dismounting. Keyboard rebinding and saved profiles use
the ordinary semantic input path. The catapult retains its siege chassis.

An accepted mount cast switches the character camera to third person and
retains the on-foot view preference. First-person toggles and the obstructed
eye-view fallback are unavailable while casting, riding or finishing the
dismount pose, including while spectating a mounted actor. Cancelling the
cast or returning to the on-foot pose restores the previous view mode without
changing the saved preference. Automatic view changes preserve look elevation
and orbit zoom.

Neural policies have a fixed mount action using the same native admission and
execution. It stops route movement for the accepted cast, then lets the assigned
route resume. Mounted and casting state is observed for self and each contact;
hidden contacts retain their last seen state. The bot inspector labels those
saved observations. [Model inputs and actions](COMBAT_AI.md#perception-and-combat)

A new mount cast requires native support, stationary input, an outdoor position
and being out of combat. A validated incoming shot also blocks the cast.
The cast lasts three simulation seconds. Movement, jumping,
another action or entering an interior cancels the cast. Incoming damage and
the resulting combat flag preserve an already accepted cast and its deadline.
The shared character HUD observes this deadline in a cast bar, also used for
bow draw, siege loading and spell charge. Held weapons show Ready at full
preparation; releasing still uses native weapon admission. Instant abilities
do not acquire artificial cast times.
Native match rules can provide an additional admission predicate. Timberline's
flag owner uses its authoritative carrier state to prevent mounting with a flag
and to end an existing ride after flag pickup.
Mounted movement adds 100% of the actor's current base movement speed before
the existing additive and multiplicative modifiers. Mounted sprint requests
give no further speed and consume no stamina. Native movement, collision,
gravity, jump admission, steering magnitude and backpedal/strafe factors still
own travel. Space plays the species' stationary flourish when stopped and
requests the normal native jump while moving.

The mount and seated rider turn toward committed physical movement. Their
presentation heading turns smoothly and stays in place when movement stops.
Player look, camera and strafe/backpedal input retain their ordinary controls.
Routed scripted riders face the next physical route leg or passing detour
while riding, ahead of a separate look request at the distant objective.
An eligible capture, flag pickup or switch interaction dismounts its actor
before starting the interaction. Active capture channels reject new mount
casts through their match owner's mount admission.

The mount button dismounts immediately at the gameplay boundary. A stationary
rider can finish the authored cosmetic dismount. Movement or combat takes
over that pose. An attack or class ability input dismounts and consumes that
attempt. Held primary and secondary inputs require release and a fresh press
before using the on-foot action. Primary, secondary, class ability and native
weapon advancement share this gate.

Entering an indoor volume schedules a dismount three simulation seconds later.
Leaving before its deadline clears the pending dismount. Enclosure comes from
placed building recipes and native covered terrain, including Hollow Moor's
buried passages and Rimegate's starting caves. New mounting is unavailable
indoors. Recipe volumes follow each object's native frame and placement scale,
and disabling a building disables its interior properties.

Damaging NPC melee hits from the rear have a 20% Dazed chance against a
possessed humanoid. Dazed dismounts a riding victim and halves on-foot speed
for four simulation seconds. A repeat proc refreshes the source-owned debuff.
The character HUD shows its remaining time, and the combat inspector exposes
the same effect.

The main menu and developer console suspend simulation accumulation without
changing the user's pause setting. Leaving either drops backlog. Play as character
requests a validated body at its castle, or takes a matching live body at the
population limit. It uses the existing possession path and normal mechanics.
F1 switches orbit/first person, hiding only the observed player's mesh. Facing
follows look/aim; reverse input backpedals at 62% and strafe uses 82% speed.
Analog magnitude is retained. The camera and held steering carry their heading
along the ground so a constant input stays straight through the moving local
frames. Render-only attack and damage timers are independent;
receiving a hit never fabricates a native attack or weapon swing.
Space requests the native jump capability; F6 pauses. Old default Space-pause
bindings migrate while other custom bindings remain. Controller A jumps while
possessed and acquires a body while watching; B/Start opens/closes menus.
Focus/Y recenters a possessed character, and stick clicks cannot release it.
Tab or controller Back toggles the tactical map with live units and structure
ownership. F2 opens the war council. Escape opens the menu. A jump requires
actual support and cannot repeat in midair. Native upward impulse, gravity,
limited air control, body/ceiling obstruction and support-crossing landings let
units clear low cover and reach the courtyard's .7/1.4/2.1 m stone tiers.
Village-house bench seats and tabletops are physical supports. You can land,
walk on them, and walk off their edges into a short fall. Downward movement
onto an unmarked solid can support an actor at the last clear swept point.
When a wall or lip catches the body while the feet are over open air, the sweep
tries a short slide into clear space. Solid footing restores jump. The next
step rechecks that contact against live bodies and enabled geometry.
When already supported on a solid such as a cut stump, a lateral step
can spend up to 6 mm of its travel on a slight rise along the top. It
still checks the intervening space and the new point of contact. This
requires existing support, a downward sweep and a clear starting body.
Flight checks the full standing column under covered terrain.
Jumping consumes no mana. Downward acceleration is 14 m/s² with a 30 m/s
terminal speed. A drop from rest of up to 8 m onto level ground is safe.
Terrain impact uses the incoming velocity into the contacted slope. A steep
surface inside the playable boundary can support a landing. The incoming
contact speed `v` deals `0.18 × max(0, v² − 224)` damage. Directional player
movement can follow a continuous downhill grade while it remains supported.
Autonomous ground routes use stairs and ramps from the sampled navigation graph.

Central budgets are in src/sim/limits.hpp:

| Resource | Hard bound | Overflow / cleanup |
| --- | --- | --- |
| Actors | 384; default shared live limit 160 | Reject spawn; lowered limits retain existing actors; dead slots reclaimed at step end |
| Animal habitats | 32 beyond the army limit | Occupied homes retry following a delay |
| Company size / companies | 12 / 64 | Join compatible nearby company, otherwise reject when full; empty groups pruned |
| Projectiles | 128 | Reject launch without consuming cooldown. Airborne and rolling states share the cap. |
| Ground runes | 96 | One per caster. Rejected placements leave mana and live runes intact. |
| Effects / events | 256 / 128 per step | Drop new presentation feedback and increment counters; effects expire |
| Corpses / projectile remnants / healing links | 96 / 128 / 64 | Evict oldest snapshot; retain for 6 / up to 9 / .65 seconds |
| Source modifiers per actor | 16 | Reject additional source/value entries; expiry/removal bounded |
| Lua plans per tick | 16 | Keep native plan; retry policy at the next actor planning cadence; count skips |
| Lua nearby observations | 24, within 24 m | Sort by intrinsic distance then RefId; truncate |
| Audio voices | 24 | Drop or replace lowest priority voice; completed voices removed |

Detachment requests expose all requested actors or none. RefId serials may have
gaps after rejected/rolled-back operations. No guarantee of contiguous IDs is
made. Presentation effects and audio never consume simulation RNG. Replay is
tested for the same seed, content and executable build; world epochs are excluded
from the digest. The digest is a diagnostic fingerprint of selected world state,
including AI, combat and deployment controls; it is not a complete snapshot and
matching hashes do not prove all future behavior is identical. Cross-platform/compiler
bitwise identity is not promised.
