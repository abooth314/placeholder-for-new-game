# Field experiments, December 18, 2026

These experiments use the native game. A number such as `g217` identifies
a set of fitted weights. Version 22 describes the binary layout shared by
several different sets of weights. The actual default roster is identified
by the [playtest manifest](../assets/core/combat-models/field/roster.json).
The [Field guide](FIELD_POLICY.md) has the controls and reproduction steps.
The [optimizer comparison](FIELD_OPTIMIZER.md) starts from random weights
and measures a separate question.

## Playtest lineup g316

The frozen six-class roster has digest `2593199779800337271` and format
26. The native export check agreed on 3,456 button, rank and choice
comparisons. Seven fresh test groups covered 528 episodes. Each matchup
used the same starts in both team orientations. The two sides of a pair
are related samples. Counts below are from the trained team's perspective
against scripted opponents. The table includes unfinished fights in every
denominator.

| Mode | Wins | Draws or unfinished | Losses | Win share |
|---|---:|---:|---:|---:|
| Mixed duels | 168 | 9 | 39 | 77.8% |
| Two control posts, 6 per side | 35 | 1 | 12 | 72.9% |
| Open fight, 6 per side, 24 seconds | 23 | 23 | 2 | 47.9% |
| Same open starts, 40 seconds | 25 | 18 | 5 | 52.1% |

The last row replays the previous 48 starts with a longer cutoff. It
adds no independent samples. Of the 23 unfinished games at 24 seconds,
two became wins, three became losses and 18 remained unfinished. Exactly
one scripted opponent survived in each unfinished game at 40 seconds.
The trained team had at least two survivors in 17 of those 18. Survivor
counts do not tell us why the team failed to close those fights.

| Duel class | Wins | Draws or unfinished | Losses |
|---|---:|---:|---:|
| Archer | 36 | 0 | 0 |
| Arcanist | 32 | 2 | 2 |
| Swordsman | 31 | 1 | 4 |
| Infiltrator | 28 | 0 | 8 |
| Oathkeeper | 27 | 0 | 9 |
| Cleric | 14 | 6 | 16 |

The ability drills scored 204 successes in 216 trials. Seventeen abilities
passed all twelve starts each. Shield Bash missed all twelve interrupt
windows. The drill requires a timely interruption. An earlier attack can
consume the opportunity. The Archer's perfect result counts duel wins,
not individual arrow hits.

The separate crowded-contact trials varied arrival time. With the trained
search and release controls the Archer found new flank, rear and distant
contacts on all 24 starts per case. It found 22 of 24 armed arrivals.
Disabling release left zero successes for the crowded flank. A wide
search by itself could not free a full list. The Cleric healed the late
and rear arrivals on 24 of 24 starts each. These are controlled drills
and do not estimate healing rates in an unrestricted fight.

The Swordsman retained the approach weights from g313. Across 144 paired
openings the movement correction added 1.85 m toward the allied wing in
the first two seconds. Forward progress changed from 6.89 to 6.65 m.
Time targeted by multiple enemies while over 5.5 m from help fell from
3.17 to 1.78 seconds, mean damage taken from 27.73 to 20.21 and deaths
from seven to two. The Oathkeeper test showed no reduction in deaths and
the Infiltrator lost more lives. Both keep their previous movement.

### Earlier large-map results

The earlier g292 test used 21,216 episodes over 212 tasks. That roster
won 435 of 576 mixed duels, 80 of 96 control games and 42 of 96 open
team fights. Moving lanes produced 8,418 hits from 9,609 resolved shots,
with 219 launches still in flight at cutoff. In separate full matches,
g292 took 23 of 24 games on Coppermere despite trailing on kills, 1,684
to 1,752. It won 11 of 12 Timberline Gulch games with one unfinished
at 2–2. These scores belong to g292. The g316 matchup check above did
not repeat either full battleground series.

## How to interpret the numbers

The earlier panels below were used to choose or diagnose models. Repeated openings
are useful for finding regressions, but can reward a model that happens to
suit those particular fights. Score a locked bank on new openings before
estimating its general performance. A win requires the mode to end with
a victory. A lead when the simulation stops remains unfinished.

A moving dummy is an easier opponent than a live combatant. The two can
have the same visible loadout. A live opponent can change direction, use
cover, interrupt the shooter or kill it. When counting physical shots,
the denominator is resolved launches, including misses and shield blocks.
An arrow still flying at cutoff has no outcome yet. A round with at
least one hit counts once, however many shots landed.

## What changed for the Archer

A shot requires a useful contact, a choice of target, the right look rate
and an accepted sequence of weapon commands. A pilot can track well and
still miss by releasing the string early. The starting positions, facing
and seeds matched across the following 396 trials, with 36 starts per
lane and eleven lanes. Equipment trials cycled through the six loadouts.
The `watch` receipts include target travel, moving ticks, launches and
native projectile results.

| Archer | Rounds with a hit | Hits / resolved | Moving, equipped, 40–46 m start | Sprinting, equipped, fixed shooter |
|---|---:|---:|---:|---:|
| g196 | 265 / 396 | 2,900 / 5,976 | 0 / 601 | 3 / 621 |
| g217 | 396 / 396 | 4,619 / 5,778 | 352 / 478 | 337 / 576 |
| g233 | 396 / 396 | 4,651 / 5,767 | 352 / 478 | 337 / 576 |
| g265 | 396 / 396 | 5,075 / 5,770 | 409 / 478 | 389 / 576 |
| g266 | 396 / 396 | 5,008 / 5,801 | 404 / 479 | 364 / 587 |

In the long moving lane the g217 shooter stayed on its mark. Each target
moved at least 38 m and spent at least 358 ticks in motion. Early firing
against a visible loadout shortened the draw. The first intervention trained
only connections to Release. A further change to lateral lead and the skill
lesson improved free shooting. In `wide217` and `wide233`, preserving the
aim and primary controls while adjusting footwork against shields and
Oathkeepers raised mixed-opponent wins from 156 to 183 out of 192. Both
won 165 of 192 same-class duels.

### Learning a correction at release

The training set `arrows25a` paired 48,067 resolved shots with their
pre-action inputs in 3,072 native rounds. Version 24 added a release
correction to the g233 Archer. The first fit, g259, improved hit rate
to 85.2% but missed every shot in eleven rounds. Some near-centre misses
passed between the legs. Below 0.92 m the simulation uses the actual
leg shapes when available. A second fit using identical settings except
for a label height of 1.27 m (g260 to g263) recovered seven rounds with
zero hits and reached 5,058 hits out of 5,771. The collision geometry
stayed the same.

The next fit (g265) used a label height of 1.31 m, lower weight on
forced sidesteps and reduced yaw and pitch corrections. It led on the
range but struggled against a moving shield. A further native search
(`ev36`, selected candidate 5) changed only the response to a visible
shield. It traded a little range accuracy for better live combat.

| Archer | Same-class wins | Mixed wins | Swordsman wins within mixed panel |
|---|---:|---:|---:|
| g233 | 165 / 192 | 183 / 192 | 30 / 32 |
| g265 | 173 / 192 | 174 / 192 | 19 / 32 |
| g266 | 173 / 192 | 187 / 192 | 32 / 32 |

Strongly weighting imposed movement in the release fit (g274 and g275)
exposed a tradeoff. Over 608 starts with both free and imposed movement,
g266 hit 6,068 / 9,202 resolved shots and g275 hit 7,013 / 9,221.
With an imposed sidestep and a stationary target at 28–36 m, g266 hit
121 / 433 and g275 hit 424 / 436. The improvement did not carry over
to enemies that suddenly reversed course. On a stationary firing line
at 32–39 m, g275 hit an evasive target just 56 / 447 times. Its
same-class and mixed duel scores fell to 164 and 184 wins respectively.

## Control posts

Eight openings on Coppermere, each played in both colors, put fifteen
Field pilots against fifteen `coppermere:scripted` pilots. Zero is the
ordinary lineup. The other lineup seeds were 761, 375, 82, 93, 118,
921 and 403. Each seed changes the starting class order while keeping the
same map and team composition. Both sets of weights completed every game.

| Roster | Wins | Captures | Kills | Points |
|---|---:|---:|---:|---:|
| g196 | 15 / 16 | 68–52 | 915–1,244 | 31,680–23,390 |
| g217 | 16 / 16 | 73–55 | 911–1,257 | 32,000–21,610 |

The g217 roster won on points despite losing more bodies. In
`copper217` it asked teammates for information 186,156 times and received
186,066 replies by the end. The lab repeated 54,269 decisions with the
same memory and contacts while withholding the reply from the second
prediction. Its destination changed 4,812 times and its mode changed
1,923 times. These two counts can overlap. This establishes that the
network acts on information. It does not measure how many wins the
information contributed.

### Playing entire games with and without requests

The `request217` experiment repeated each opening in both colors with
g217 and with its two question outputs disconnected (g242). The other
weights, rival, starting actors and public posts matched. Only the
timing measurements in the route setup record varied. All 48 games
finished. The first four lineups were familiar and eight were new.

| Starts | Request wins | Silent wins | Only requests won | Only silent won |
|---|---:|---:|---:|---:|
| 8 familiar | 8 | 6 | 2 | 0 |
| 16 new | 13 | 15 | 1 | 3 |

Across the new lineups one favored questions and three favored silence.
The two-sided sign test on lineups gives p = 0.625. The other four tied.
Overall 294,429 replies arrived for 294,571 requests before the final
ticks. The paired decision audit saw 6,955 destination changes and
2,852 mode changes among 85,191 sampled predictions with advice.
The asking squad scored 1,521 kills and suffered 1,833 opposing kills.
Without requests it scored 1,318 and suffered 1,067. The answers changed
play, but this test gives no clear winner on game outcomes. These counts
apply to this roster and the control-post map.

The `info266` study changed the handling of replies on four familiar
lineups in both colors. These results were used for selection. Each
request rate divides the squad's total requests by total match time.

| Practice | Wins / 8 | Kills | Points | Requests | Requests per second |
|---|---:|---:|---:|---:|---:|
| g266, existing | 8 | 526–531 | 16,000–11,330 | 99,907 | 9.28 |
| g268, spread | 7 | 480–413 | 15,850–11,480 | 100,709 | 9.43 |
| g269, relieve an isolated defender | 5 | 498–728 | 15,000–13,780 | 103,410 | 9.01 |
| g270, renew aging reports | 8 | 515–540 | 16,000–11,220 | 62,730 | 6.00 |

The renewal lesson kept permission to ask earlier during an alarm.
62,701 replies arrived before cutoff. The less frequent requests look
promising for reducing traffic. Neither reduced casualties nor more
wins are established by these games.

## Why the Arcanist needs both kinds of movement tests

On 504 matched starts in `bolts217` and `bolts234`, the first look-rate
change raised hits from 1,549 / 2,313 to 1,997 / 2,337. In particular it
hit sprinting targets 161 / 180 times, up from 63 / 180. Several imposed
sidesteps fell short of the movement threshold. The comparison counts all
starts. A newer panel exposed the difference between injected footwork
and the caster's own much faster reversals.

On a downhill lane in `wtest234`, the pilot tracked a stationary
opponent for 119 decisions. It began placing a rune 15 times. All 14
release attempts were rejected and it fired no bolt. It had aimed for
flat ground even though the target was below it. The hillside lesson
uses the target's measured elevation and practices giving ordinary shots
priority beyond rune range. On 18 downhill starts the unassisted caster
went from no launches to 26 hits on 63 resolved bolts. The same starts
with a passive ally went from 4 hits on 4 resolved bolts to 45 on 78.
The low number of shots in the earlier run illustrates why accuracy alone
can be misleading.

In a second experiment (`ev33a`), training twelve connections to yaw
on top of the hillside and sprint lessons taught the caster to use
its own movement clock. The downhill results reached 54 / 64 alone
and 77 / 79 with a teammate. The uphill results reached 61 / 72 and
75 / 79. Over the entire `hill` panel, hits went from 476 / 1,142 to
996 / 1,349. In mixed duels (`mage217` vs `mage243`) the same change
increased wins from 93 to 110 in 120 starts. Both won all 120
same-class duels. These tests compare the combined changes.

The movement clock did poorly when the caster could not follow its own
movement command. In the shorter stationary firing-line drill with
an equipped target (`perch-armed-watch-short`), hits fell from 146 / 146
to 66 / 147 compared with the sprint lesson alone. On imposed armed
sidesteps they fell from 165 / 173 to 110 / 175. This motivated a separate
experiment with movement feedback.

Using 6,911 resolved training shots from `orbs25a`, the g262 fit
corrected the final turn when releasing a bolt. A further search against
visible bows on the training partition (`ev37`) produced g267.

| Arcanist | Short lane hits | Hill panel hits | Same-class wins | Mixed wins |
|---|---:|---:|---:|---:|
| g243 | 1,821 / 2,405 | 996 / 1,349 | 120 / 120 | 110 / 120 |
| g262 | 1,975 / 2,406 | 1,035 / 1,347 | 120 / 120 | 103 / 120 |
| g267 | 1,970 / 2,409 | 1,045 / 1,354 | 120 / 120 | 115 / 120 |
| g276 | 2,007 / 2,409 | 997 / 1,357 | 119 / 120 | 115 / 120 |

The g276 alternative emphasized imposed sidesteps during fitting.
It gave the largest short-lane hit count, with fewer hits on the hill
panel than g267. Each panel used the same starts across the four banks.

## Pathfinding and simulation

The paired `hub22d` runs measured the static route solver on this
machine. Each map used 16 samples per GPU variant and 32 CPU reference
samples. Median solve times exclude level loading and rendering.

| Map | CPU | One GPU lane per vertex | Cooperating GPU lanes |
|---|---:|---:|---:|
| Coppermere | 13.83 ms | 24.81 ms | 12.33 ms |
| Timberline Gulch | 28.28 ms | 59.57 ms | 13.83 ms |

Verification compared all 200,780 and 241,098 route costs respectively.
Runtime movement and collision remain on the CPU. In `queue22l`, deferring
expensive edge tests until a candidate reached the front of the queue
reduced search time from about 15.6 to 5.2 seconds in 180 simulated
seconds of Timberline. Total step time went from about 57 to 45 seconds.
CPU and GPU matched at all 36 recorded ticks for each policy. Changing
the queue policy itself changed some routes and combat outcomes.

A separate movement test caught a destination shifting 1.6 m. The queue
kept the old route while the follower refused it. Both now use the same
admission rule on a long trip and refresh the final approach. A second
test reproduced a four-metre fall beside the Ember tunnel exit. The
landing now supports a jump and return on both sides at both bases.

The `abc25` test ran a single native simulation at a time, with the
g254 roster, Blue, lineup 761, CPU routes and 120 simulated seconds
per run. Both maps ran the variants in order A B C C B A. Each cell
is the mean simulation step time in seconds over two repetitions.

| Map | A, no bot prefetch | B, batched terrain sight | C, also clip spans by collider |
|---|---:|---:|---:|
| Timberline Gulch | 30.92 | 30.28 | 25.73 |
| Coppermere | 22.91 | 22.78 | 22.62 |

The ordered state digests and scores matched at all 12 Timberline and
24 Coppermere checkpoints in each run. The Gulch bot contact sight
timer fell from 9.48 to 4.94 seconds. A building can span a road even
when its actual colliders leave the way open. The broad phase now
clips against the expanded bounds of its individual colliders in
three Klein coordinates. Exact native samples still decide whether
the view is blocked. These timings exclude loading and rendering.
They describe one opening on this machine.
