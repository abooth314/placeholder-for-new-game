# Native console

Backtick opens the application console on the title, battlefield list, Settings,
LAN Lobby and throughout every battlefield. Press Backtick or Escape to close
it. In a match it suspends simulation and leaves the upper world visible for
clicking a character, tree, castle or structure to select its native RefId.
The hub supports `help`, `coc`, `clear`, `close` and `qqq` before a world is loaded.
Tab completes commands and Up/Down recalls history across scene changes.
RefIds display in `0x` hexadecimal. Input accepts decimal or hexadecimal and
retains epoch/generation checks.

An unprefixed target command uses the selection, then the possessed actor.
`player` resolves the **current** possessed actor every time; it never retains
a former body after possession or respawn. Prefixes include `player.getav health`,
`selected.getpos`, and `<RefId>.kill`. `ref <RefId>`/`prid` changes selection;
`ref none` clears it. Closing and reopening the console keeps the selected
reference as long as it remains live in the same battlefield.
`help <command>` and `av` expose exact syntax/policies.

| Commands | Native behavior |
| --- | --- |
| help, av, catalog, units, lookup, refs, search, stats | Discover loaded content, values, live references and counters |
| coc [destination] | List locations or open a fresh battlefield session from the title or a running game |
| restart | Start a fresh match on the current battlefield |
| arena alternate [on/off] | Queue or stop alternating Arena rounds, or show the current status and CSV path |
| ref/prid/select, inspect, player, getbase, getfaction | Select and inspect general positioned objects |
| getav, getbaseav, getavinfo | Effective/base/source reads |
| setav/forceav, modav, damageav, restoreav | Set or offset base values, morale and pools; damage/restore act on current pools |
| getarmor, setarmor | Read/change a live actor's combat armor class |
| kill | Kill an actor or ruin a castle; decorative props reject mortality operations |
| punish [magnitude] | Kill the selected RefId and apply a terminal penalty to its current learning decision |
| killall [anchor] | Clear hostile units relative to player/anchor faction; without either, clear all live units; structures remain |
| tai [on/off] [target/all] | Toggle native actor or global AI; player input is separate |
| tcai [on/off] | Toggle native combat globally, including the player; movement continues |
| tmisspenalty [on/off] | Toggle learning penalties for empty melee swings, missed arrows, non-siege spell projectiles and Judgment misses in the current battlefield |
| var [name [value]] | List, read or write exposed native runtime variables. Aliases are `vars`, `getvar` and `setvar` |
| setstealth <0..40> [target] | Set `stealth.detectability` for a live actor. `getav stealth` reads the effective factor |
| tgm, tim | God mode protects against damage and lethal terrain landings. Immortal mode keeps one health. Both default to the possessed actor |
| tcl [on/off] | Toggle movement through solids for the possessed character. Look up or down and move forward to change altitude |
| spawn/placeatme, possess, release | Normal native spawning/controller transfer with policy, clearance and budgets |
| spectate [target], unspectate | Follow a live character's view from Watch mode or return to the battle camera |
| getpos, setpos, modpos | Fermi ground X/Y and normal Z in metres; read, write or offset an axis |
| getposraw, getangle, getdistance, moveto | Raw native point components, local yaw, ambient geodesic metres, validated teleport |
| set, damage, mod, unmod, relation | Preserved base/source/diplomacy commands |
| sgtm .5..4, close, qqq/quit/exit | Simulation speed (up to 20 in the AI Test Cell), close console, graceful application quit |

`restart` closes the console and resets the current match in the same window.
It keeps the battlefield, seed, curvature and configured match rules, and
returns to the battlefield's opening deployment. The Testing Room and AI Test
Cell start their opening practice setups immediately.

In an Arena such as Elimination, deploy two hostile teams and choose **Watch
the match**. Enter `arena alternate on` and close the console to queue
Learn vs Learn for the next fresh round, then Scripted vs Learn for the round
after it. The first deployed faction in Team settings becomes Scripted on
comparison rounds. `arena alternate off` ends the series at the current round's
boundary. `arena alternate` shows its status and log path. [Arena comparison logs](COMBAT_AI.md#arena-comparison-rounds)

Rimegate Valley and Coppermere use the shared console. `possess` selects an
eligible existing field soldier and `release` enters Watch mode. Use the battle
menu to change class or team. `var` lists `simulation.ai` and `simulation.combat`
in every battlefield. Valley also
exposes `valley.iron.reinforcements` and `valley.ashen.reinforcements`. A write
updates that army's current tickets and cap. A stock of `-1` is unlimited.

While watching a battle, click a live character and choose **Spectate actor**,
or enter `spectate` with their RefId selected. `spectate <RefId>` also works.
The view follows the character's look and shows their resources, cooldowns,
and weapon actions with their existing controller in charge. **Stop spectating**,
`unspectate`, and `spectate off` return to the battle camera. **F1** toggles
the saved **Character camera** setting used for spectating and joining battle.

`punish` applies a learning reward of −1.30 by default, twice the ordinary
terminal death penalty. For example, `punish 0.9` applies −0.90 to the selected
learning actor and kills it. Use a nonzero magnitude up to 3, with either sign.
Frozen, scripted, and other targets without a live learning decision receive
the same administrative death as `kill`. A RefId prefix such as
`<RefId>.punish 0.9` targets that object directly.

Timberline Gulch exposes `gulch.moonwood.captures`, `gulch.ember.captures`,
and `gulch.captures_to_win`. Use `var` to list them, `getvar` to read a value,
and `setvar` to edit it. Team captures are non-negative integers. The default
target is 3 and `-1` gives unlimited captures. A live match ends when the
leader reaches a finite target. A tie can keep the match going. Raising the
target, reducing the leader's score, or setting unlimited can resume a
completed match. **New battle** keeps the target and starts both scores at zero.

`coc testingroom` opens the practice room with a possessed Swordsman.
The two straw bullseye dummies regenerate and stop at 1 HP. The center iron
dummy is immune. The friendly dummy with the green cross starts at 1 HP and
drains back to 1 at 10 HP per second after a heal. Use `restart` to reset the
setup. The left side has a jump course and 4 m, 8 m, and 12 m drop
platforms. The right side has a house and cover. The pause menu can deploy
other classes into the room.

`coc aitest` opens the AI Test Cell. The bots start parallel weapon and class
ability drills in a training profile checkpoint. The HUD offers level, rear,
uphill and downhill target setups and a Distractions setting for moving
contacts or live fire. Its scoreboard shows hits and attempts from independent
rounds. [AI Test Cell](COMBAT_AI.md#ai-test-cell)

`tmisspenalty off` disables the bot learning penalty for new misses.
`tmisspenalty on` restores it, and `tmisspenalty` flips the current setting.
Read it with `getvar combat_ai.miss_penalty`. Each new battlefield starts with
the penalty enabled. Attacks still resolve and register misses normally.
The current battlefield keeps its setting when you switch bot models.

The [Field exhibitions](FIELD_POLICY.md#watch-a-roster) use the included
trained weights. `coc fieldrange` follows one Archer on a moving-target lane.
`coc fieldlong` anchors a shooter opposite a distant crossing target.
`coc fieldskills` and `coc fieldduels` exercise all six trained classes.
`coc fieldarena` and `coc fieldposts` match the trained roster against
scripted opponents in elimination and control games.
`coc fieldmere` starts the full Coppermere battle with trained Blue and
scripted Red. The original `coc coppermere` keeps your usual settings.
`coc fieldgulch` launches a 10v10 Timberline Gulch flag match with the
trained Moonwood side. Both exhibitions restore your team choices when saving.

`coc play` opens the normal sandbox setup. `coc greenmarch`,
`coc threecrossings`, `coc hollowmoor`, and `coc sunwardbasin` select its
individual maps. `coc arena` launches the saved Skirmish preset on Combat Arena,
and `coc elimination` launches its saved Elimination preset. `coc rimegate` and
`coc coppermere` open their own deployment
screens. `coc title` returns to the hub. The full content IDs also work.

Examples:

```text
player.getav health
player.setav health 100
player.restoreav health 25
player.restoreav mana 30
player.restoreav stamina 50
player.setav morale .8
player.setav movement.max_speed 4.5
player.setstealth 0.5
player.getav stealth
var simulation.combat on
setvar valley.iron.reinforcements -1
getvar valley.ashen.reinforcements
setvar gulch.moonwood.captures 2
setvar gulch.ember.captures 1
setvar gulch.captures_to_win -1
player.setarmor heavy
getavinfo combat.damage_multiplier
tgm
tcl
tai off all
killall
qqq
```

`tcl` suspends collision and gravity while you steer. Forward and backward
movement follow the slope of your aim. Switching it off inside solid material
tries to restore footing in the same ground column, then returns to the entry
point if that footing is blocked. Releasing the character ends noclip.

`getpos` reports X/Y ground coordinates and Z height in metres, following the
Mandelrift/Bethesda convention that Z is vertical. `getpos x`, `getpos y` and
`getpos z` read one axis; `player.getpos` always reads the possessed actor.
The ground coordinates are a Fermi chart of the curved world, not global
Cartesian distances. `getdistance <RefId>` continues to measure the actual
ambient geodesic distance in the map's metric. `getposraw [t|x|y|z]` reads the
dimensionless native point components. `getpos t` is a compatibility alias for
raw t. Raw y is the internal normal component, whereas console Z is height in
metres. Raw components cannot be edited independently.

```text
player.getpos
player.getpos x
player.setpos x 12.5
player.setpos y -8
player.setpos z 4
player.modpos z 2.5
player.modpos x -3
getposraw selected
```

`setpos <x|y|z> <number> [target]` sets the requested coordinate. `modpos` uses
the same syntax and adds the given offset to that coordinate. Both leave the
other axes unchanged and support player/selection/RefId targets. They place the
actor exactly at the edited point, including above a floor, inside a solid or
outside the map. Native physics resumes from that point when the console closes.
Use `moveto` for supported placement. The commands still require a live actor
and finite coordinates within the native numerical domain; props and castles
expose position reads.

`health`, `maxhealth`, `mana`/`magicka`, `maxmana`, `manarate`, `stamina`,
`maxstamina`, `staminarate`, `rage`, `focus`, and `energy` are aliases
for documented values. `speedmult` means native maximum speed in metres/second.
Ability resource pools require authored capacities. For example,
`player.setav rage 50` sets current Rage and `player.setav rage.regen -2` sets
its rate in points per simulation second.
Castles use the same value commands, armor edits and damage protection toggles
as actors. Select a castle or prefix its RefId to run commands such as
`damageav health 500`, `restoreav health 250`, and `modav maxhealth 1000`.
Lethal damage begins the castle's native ruin and rebuild cycle, and its RefId
still works for inspection. Decorative trees, houses and bridges support
selection, inspection and position reads.
