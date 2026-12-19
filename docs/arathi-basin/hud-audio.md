# HUD and sound

## Classic player HUD

In the 2025 Classic match, two compact yellow text lines sit near the top middle. One starts with the Alliance crest, the other with the Horde crest. Each displays the occupied-base total and the running resource total against 2,000. The upper-left unit and target frames, party/grid frames and action bars are separate player UI. When the battlefield map is opened, a parchment panel shows node icons, faction starts, paths, water and friendly position markers. The arena identity and local terrain also appear in the top-right minimap area. [Classic resource HUD at 02:05](https://www.youtube.com/watch?v=WjZLPJcmPNM&t=125s), [Classic map at 01:21](https://www.youtube.com/watch?v=WjZLPJcmPNM&t=81s)

The official Fall Conquest recording adds an esports overlay with team names, series score, elapsed clock, two team rosters, one or two observer panes, and a tactical inset with tracked players. In the split view, the native-style base/resource text is visible in each pane below the broadcast frame. The broadcast clock and series score belong to the production overlay. [2020 observer view at 01:03:59](https://www.youtube.com/watch?v=lb9gse3BGG8&t=3839s)

## Retail player HUD and results

Retail's December 2020 recording shows paired narrow progress bars along the top center, blue for Alliance on the left and red for Horde on the right. The crest faces outward. Current/target text sits over the fill, and small shaped base icons display underneath. The colors, brightness and icons provide ownership and contested-state cues. During the opening, faction-tinted icons are already visible while the score remains zero. In the midgame, the roles can be read concurrently from bar growth, icon clusters, match chat and the map.

The larger parchment view shows the two named bases, icon landmarks for the five objectives and the paths and bridges over water. The minimap in the standard match is a separate local view with a place label. Extra frames in this player recording contain enemy rosters, predicted finish time and addon timers. Those frames provide evidence for the addon layout visible in this recording. [Retail map](https://www.youtube.com/watch?v=j26tqYzkrcI&t=45s), [Retail scoring bars](https://www.youtube.com/watch?v=j26tqYzkrcI&t=160s), [Capping addon's supported overlays](https://github.com/BigWigsMods/Capping)

The results panel in the recording fills the center and uses the winning faction's crest and a broad victory heading. It shows both final scores, player rows and team filter tabs. The columns include player name, killing blows, honorable kills, deaths, damage and healing, bases assaulted and bases defended. Player reward and progress appear beneath the rows. The exit button counts down with roughly two minutes shown on the sample capture. The central objectives are measured separately from PvP and personal combat totals. [Retail results at 13:35](https://www.youtube.com/watch?v=j26tqYzkrcI&t=815s)

## Blitz objective tracker

The player POV has an Objectives pane labeled for Arathi Basin, with location names, colored horizontal countdowns, and separate bars for simultaneous captures. At about 3:00, it shows blue Stables and red Farm timers with the paired 1,500 score widget still visible. The early chat includes the begin announcement, faction-color assaults and subsequent ownership confirmations. Blizzard's description says that a shield visual indicates a currently locked node. UI placement varies with the player's layout and addons. [Blitz POV at 03:00](https://www.youtube.com/watch?v=egT9FL738Ns&t=180s), [Blizzard objective timer and shield description](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl)

## What each state communicates

| State | World cue | Team feedback |
| --- | --- | --- |
| Before gates / neutral | Closed faction start gate and neutral capture poles | Countdown and start notice. Node exists without ownership. |
| Interaction underway | Player casting at the node flag | Local cast bar and interruption possibility. |
| Contested | Changing banner and claimant tint | Claim or assault announcement. Contested icon separate from occupied status. Scoring base count excludes it. |
| Occupied | Full faction fabric or associated faction effect | Taken announcement and occupied styling. Future resource awards at the team's new rate. |
| Defended | Original faction styling restored | Defense counts as its own scoreboard statistic. Capture-family cue in the Classic reconstruction. |
| Blitz locked / resetting | Shield and timed change | Countdown under Objectives. Scoring during lock, then a brief reset and a new claim opportunity. |
| Near win / final | World stays in view behind results | Team-wide warning, winner feedback and final scoreboard. Post-game exit countdown is a separate clock. |

Classic implementation lookup values are in [presentation.json](presentation.json). Examples include Alliance/Horde score world states 1776/1777, occupied-base totals 1779/1778, max 1780, near-victory 1955, plus four per-faction node status values for each location. These IDs are historical client-facing state references. [CMaNGOS Classic state header](https://github.com/cmangos/mangos-classic/blob/2872ec958f4a16c268f763f8160aa9d787653413/src/game/BattleGround/BattleGroundAB.h)

## Sound cue lookup

| Event | Alliance cue ID | Horde cue ID | Evidence and use |
| --- | ---: | ---: | --- |
| Begin, when the start gate releases | 3439 | 3439 | Common battleground cue in CMaNGOS Classic. Record independently of the gate animation and addon countdown. |
| First claim of neutral node | 8192 | 8192 | Common objective cue in the Classic reconstruction. |
| Assault a claimed or held node | 8212 | 8174 | Faction choice in Classic and modern community implementations. |
| Settle a node into owned state | 8173 | 8213 | Faction capture cue. |
| Defend and restore occupancy | 8173 | 8213 | Capture-family cue in Classic and modern reconstruction paths. |
| Near victory | 8457 | 8456 | Team-wide alert. Classic reconstruction uses an 1,800 reference threshold and tests for crossing above it. The modern reconstruction uses 1,200. |
| Win / results | 8455 | 8454 | Generic Classic victory cues. |

The archive contains the ten isolated client files associated with these SoundKits in TBC Anniversary build `2.5.6.69546`. For example, the original start horn is FileDataID 566726, a mono Vorbis clip at 22,050 Hz lasting 8.01 seconds. Faction assignments come from the checked implementation paths. The recorded filename alone can suggest a different faction, as with Alliance assault kit 8212 using `pvpflagtakenhorde.ogg`. Separate Retail mixed excerpts cover gate opening and results, and a Blitz excerpt covers first settlements. [Isolated files and technical metadata](<D:/Battleground Research/Arathi Basin/documents/tbc-anniversary-69546/audio-files.json>), [client kit entries](https://wago.tools/db2/SoundKitEntry/csv?build=2.5.6.69546), [Classic objective IDs](https://github.com/cmangos/mangos-classic/blob/2872ec958f4a16c268f763f8160aa9d787653413/src/game/BattleGround/BattleGroundAB.h), [modern implementation](https://github.com/TrinityCore/TrinityCore/blob/7190ad9ed0231fe8e08ba9e8ac42bb49ebcb1c6d/src/server/scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp)

Both inspected score paths publish regular resource changes as state updates, with a separate sound branch when crossing the near-win threshold. An audible cue near an ordinary resource increment may come from combat, a simultaneous ownership change or an addon. [Classic score update](https://github.com/cmangos/mangos-classic/blob/2c1eee6537e071e46c4fcc96446a4a487777b15c/src/game/BattleGround/BattleGroundAB.cpp), [modern score update](https://github.com/TrinityCore/TrinityCore/blob/7190ad9ed0231fe8e08ba9e8ac42bb49ebcb1c6d/src/server/scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp)

Playable cue references from the public sound catalog include the [opening countdown tick](https://thewowdb.com/sounds/bg-countdown-tick/), [countdown end](https://thewowdb.com/sounds/bg-gates-open/), [Alliance victory](https://thewowdb.com/sounds/pvp-victory-alliance/) and [Horde victory](https://thewowdb.com/sounds/pvp-victory-horde/). The source identifies victory cues as fanfares, with a drum-led Horde cue. The IDs above are scoped to the checked implementation. The local extracts are useful for hearing those cues in a match mix.

## Music and spatial sound

| Legacy client context | Table assignment | Isolated audio |
| --- | --- | --- |
| Outdoor root area | Ambience 37, kits 4187 by day and 4188 by night | Plaguelands day and night loops, about 60 s each. |
| Root-area music | ZoneMusic 219, kit 6350 | Battle06, a 62.41 s cue. |
| WMO town hall rows | Ambience 50, kit 4214 | Large room tone, 59.55 s. Listed on selected groups and the Horde named row. |
| Gold Mine named WMO row | Ambience 34, kit 4182. ZoneMusic 193, kit 5455. | Standard mine ambience, 56.95 s, plus two Cursed Land music files. |
| Defiler's Den named WMO row | ZoneMusic 204, kit 6065 | Ten Mystery zone music tracks. |
| Underwater area-table rows | Ambience 2172, kit 4209 | Underwater loop, 5.87 s. |

These relationships describe client table entries, including WMO name-set and group overrides. The live selection, layering, volume, distance and timing depend on the instance and audio settings. The terrain chunks have zero nonempty `MCSE` sound-emitter payloads in this build. Other systems and models can still produce positional sound. [Area table](https://wago.tools/db2/AreaTable/csv?build=2.5.6.69546), [WMO area table](https://wago.tools/db2/WmoAreaTable/csv?build=2.5.6.69546), [sound ambience](https://wago.tools/db2/SoundAmbience/csv?build=2.5.6.69546), [zone music](https://wago.tools/db2/ZoneMusic/csv?build=2.5.6.69546), [28 verified clips](<D:/Battleground Research/Arathi Basin/media/audio/tbc-anniversary-69546>)

Blizzard credits Glenn Stafford for the remastered Arathi Basin music. The Tides of Vengeance suite puts its Arathi Basin segment at 02:43:13, after Warsong Gulch. This is a music reference separate from scoring events. The remaster walk-through and the Classic release trailer have edited music tracks. Use no-commentary player footage for timing a sound against a HUD event. [Blizzard music list and credits](https://news.blizzard.com/en-gb/article/23492553/follow-the-tides-of-music-from-battle-for-azeroth), [official suite at 02:43:13](https://www.youtube.com/watch?v=WG2MT2iMezo&t=9793s)

For a spatial sound survey, record the gate and iron or timber barriers, water and falls from each bank, uphill/outdoor attenuation, the smithy fire and workshop interior, saw/hoist, mine mouth versus interior, fields/foliage, mounted or walking surface effects, and the graveyard resurrection effect. Existing source clips can contain spell effects, crowd noise, commentary and music. They do not establish a complete environmental emitter inventory.
