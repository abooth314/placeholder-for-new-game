# Rules and timing

## Identify the queue first

| Edition or queue | Teams | Winning score | Evidence |
| --- | --- | ---: | --- |
| Original / WoW Classic / 20th Anniversary Classic | 15 per side | 2,000 | [Blizzard Classic launch](https://news.blizzard.com/en-us/article/23320961/wow-classic-arathi-basin-now-available), [Anniversary launch](https://news.blizzard.com/en-us/article/24182548/wow-20th-anniversary-edition-phase-3-honor-cap-arathi-basin-and-more-now-live) |
| 2020 Classic Fall Conquest | 15 per side | 2,000 | Blizzard's rules §4.2(f) specify the engagement and a replay for a tie. [Tournament rules](https://bnetcmsus-a.akamaihd.net/cms/template_resource/2OYRK2FDRI6S1599689519696.pdf) |
| Wrath after patch 3.2.0 | Standard 15 per side | 1,600 | Patch notes reduce the target from 2,000. [Historical 3.2 notes](https://www.wowhead.com/classic/news/patch-3-2-call-of-the-crusade-review-112530) |
| Cataclysm 4.1 Rated | 10 per side | Version dependent | Blizzard documents the rated roster and a 7 s flag interaction at that time. [4.1 notes](https://news.blizzard.com/en-us/article/2657803/patch-4-1-rise-of-the-zandalari-updated-5-2) |
| Retail standard | Up to 15 per side | 1,500 | A 2020 Retail recording shows the live cap and a 1500–814 final. [Results at 13:35](https://www.youtube.com/watch?v=j26tqYzkrcI&t=815s) |
| Shadowlands 9.2 rated | 10 per side in the recording | 1,500 | Five-base Alliance hold and 1500–74 result. [Rated match at 5:28](https://www.youtube.com/watch?v=_m60Zt6kN_U&t=328s) |
| TWW-era Rated Battleground Blitz | 8 per side | 1,500 | Player HUD sample. The initial Brawl announcement gives the format and objective cycle. [Player footage](https://www.youtube.com/watch?v=egT9FL738Ns&t=171s), [Blizzard Blitz announcement](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl) |

Patch 1.7 introduced the battlefield in September 2005. Blizzard released the visual remaster in 8.1.5 in March 2019. The legacy instance is map `529`, root area `3358`. The remaster is map `2107`, root area `10053`. Area `10440` is another database entry with the same name, on map `2177`. See [boundaries](boundaries.md#instance-display-map-and-terrain-extents) for UI map IDs and extents. [Retail area table](https://wago.tools/db2/AreaTable), [8.1.5 release](https://news.blizzard.com/en-us/article/22927091/new-allied-races-and-more-now-live), [modern script registration](https://github.com/TrinityCore/TrinityCore/blob/7190ad9ed0231fe8e08ba9e8ac42bb49ebcb1c6d/src/server/scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp)

## Classic resource awards

Fully held bases determine each team's rate. Kills affect control and personal PvP statistics. Resource awards come from occupied objectives. Average per-second and per-minute figures are arithmetic equivalents of discrete awards. Starting at zero and waiting for the first complete interval gives the steady-state times shown here.

| Bases held | Resources each award | Interval | Average per minute | From zero to 2,000 | Evidence |
| ---: | ---: | ---: | ---: | ---: | --- |
| 0 | 0 | — | 0 | — | Contested and neutral points generate zero. |
| 1 | 10 | 12 s | 50 | 40:00 | Observed in both the 2020 and 2025 captures. |
| 2 | 10 | 9 s | 66⅔ | 30:00 | Observed in the 2025 capture. |
| 3 | 10 | 6 s | 100 | 20:00 | Observed in the 2025 capture. |
| 4 | 10 | 3 s | 200 | 10:00 | Observed in the 2025 capture. |
| 5 | 30 | 1 s | 1,800 | 1:07 | Observed in the 2020 Classic five-cap recording. |

In the 2025 recording, Horde with one base shows 10 → 20 → 30 → 40 at the first visible one-second samples around 1:28, 1:40, 1:52 and 2:04. Alliance with two bases shows 180 → 190 → 200 → 210 → 220 around 3:47, 3:56, 4:05, 4:14 and 4:23. In the same 2–3 hold the third-base side updates at approximately 3:41, 3:47, 3:53, 3:59 and onward. Alliance with four bases goes 1300 → 1310 → 1320 → 1330 around 14:24, 14:27, 14:30 and 14:33. Avoid the edit around 15:04. [2025 Classic capture](https://www.youtube.com/watch?v=WjZLPJcmPNM&t=86s), [Official 2020 broadcast](https://www.youtube.com/watch?v=lb9gse3BGG8&t=3825s), [CMaNGOS data](https://github.com/cmangos/mangos-classic/blob/2872ec958f4a16c268f763f8160aa9d787653413/src/game/BattleGround/BattleGroundAB.h)

Wowhead's 2025 Classic and Fresh pages list 11 s and 10 s for one and two held bases. The recordings support 12 s and 9 s in the observed matches. Fresh realm equivalence remains unverified. The Wrath-era AzerothCore reconstruction uses the same increment and interval table with a 1,600 target, with its own scheduling implementation. [Classic guide](https://www.wowhead.com/classic/guide/arathi-basin-battleground-strategy-wow-classic), [Fresh report](https://www.wowhead.com/news/the-arathi-basin-battleground-is-now-live-wow-classic-fresh-376225), [AzerothCore history](https://github.com/azerothcore/azerothcore-wotlk/blob/f0b348004a07fbda6559cc7c9971bae9859b0901/src/server/game/Battlegrounds/Zones/BattlegroundAB.h)

The 2020 five-cap recording shows Horde on five bases with 1,660 at 7:46, then 1,690 at 7:47, 1,720 at 7:48, and a further 30 on each one-second sample through 1,990 at 7:57. At 7:58 the displayed total reaches 2,000, for a final credited increment of 10. Alliance stays at 220 with zero bases in the sampled period. [Classic five-cap at 7:46](https://www.youtube.com/watch?v=x4nDqAV0Ny8&t=466s), [score strip](<D:/Battleground Research/Arathi Basin/media/images/surveys/classic-five-base-scores.jpg>), [sample rows](timing.csv)

## Retail standard resource awards

| Bases held | Resources each award | Interval | Average per minute | From zero to 1,500 | Evidence |
| ---: | ---: | ---: | ---: | ---: | --- |
| 0 | 0 | — | 0 | — | Observed during initial assault states. |
| 1 | 2 | 2 s | 60 | 25:00 | Observed. |
| 2 | 3 | 2 s | 90 | 16:40 | Observed. |
| 3 | 4 | 2 s | 120 | 12:30 | Observed. |
| 4 | 7 | 2 s | 210 | 7:10 | Observed. |
| 5 | 60 | 2 s | 1,800 | 0:50 | Documented and encoded in the modern reconstruction. |

At about 1:50 the Horde score rises in steps of 2. Around 2:40 the same HUD shows Alliance gaining 3 and Horde gaining 4 in parallel every two seconds. From about 4:11 Horde moves 288 → 295 → 302 → 309 with four occupied node icons. The UI uses subdued icons for some states. The presence of a colored icon alone is insufficient to count that side's scoring bases. [Retail recording](https://www.youtube.com/watch?v=j26tqYzkrcI&t=160s), [standard resource table](https://warcraft.wiki.gg/wiki/Conflict_in_Arathi_Basin), [TrinityCore reconstruction](https://github.com/TrinityCore/TrinityCore/blob/7190ad9ed0231fe8e08ba9e8ac42bb49ebcb1c6d/src/server/scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp)

A March 2019 Comp Stomp recording independently shows five occupied icons with 914 → 974 → 1034 → 1094 at 7:02, 7:04, 7:06 and 7:08. It shows 1454 → 1500 at the end, demonstrating why the terminal delta can be smaller. This is direct evidence for the BFA PvE brawl. The standard Retail row 5 is supported by its own rule sources. [Comp Stomp five-base period](https://www.youtube.com/watch?v=Nh2XtZUgjkU&t=422s), [standard Retail table](https://warcraft.wiki.gg/wiki/Conflict_in_Arathi_Basin)

In the 2022 Shadowlands rated match, all five Alliance icons are occupied as the UI shows 1,041 at 5:28, 1,101 at 5:29, 1,161 at 5:31, and 60 more every two seconds through 1,461 at 5:41. The total reaches 1,500 at 5:43 with a final 39 credited. Horde stays at 74. The rated and Comp Stomp observations agree with the published standard five-base rate. Direct standard-queue footage with all five held remains open. [Shadowlands rated five-base period](https://www.youtube.com/watch?v=_m60Zt6kN_U&t=328s), [rated score strip](<D:/Battleground Research/Arathi Basin/media/images/surveys/shadowlands-rated-five-base-scores.jpg>)

## Blitz resource awards

| Bases held | TWW-era points per 2 s | Average per minute | Evidence |
| ---: | ---: | ---: | --- |
| 0 | 0 | 0 | Observed before the first settlement. |
| 1 | 7 | 210 | Observed at about 2:51, 2:53, 2:55 and 2:57. |
| 2 | 10 | 300 | Documented table. |
| 3 | 15 | 450 | Documented table. |
| 4 | 50 | 1,500 | Documented table. |
| 5 | 65 | 1,950 | Documented table and addon maintainer's first-hand timed report. |

The documented predecessor table is 7/10/13/20/80. The published Blitz mechanics are a 4 s interaction followed by 30 s contested, then a 45 s scoring lock and 5 s reset before the node can be claimed again. A shield marks the locked node, and the Objectives panel shows timers. Undermine shifted the initial flag spawn at Blacksmith, Gold Mine and Lumber Mill 4 s later relative to the previous schedule. Blizzard's Midnight notes refer to 100% Swift Pursuit on large maps including Arathi Basin. [Rated POV](https://www.youtube.com/watch?v=egT9FL738Ns&t=171s), [Blitz table and change history](https://warcraft.wiki.gg/wiki/Battleground_Blitz), [5-base measurement](https://github.com/BigWigsMods/Capping/issues/150), [Blizzard mechanics](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl), [Undermine notes](https://news.blizzard.com/en-gb/article/24179386/undermine-d-content-update-notes), [Midnight notes](https://news.blizzard.com/en-us/article/24244455/midnight-pre-expansion-content-update-notes)

## Match time limits and ending

Classic's published finish condition is first to 2,000. Fall Conquest §4.2(f) specifies playing until that threshold and replaying ties. A separate fixed clock for a normal Classic or Retail lobby, a retail Blitz hard cap, and short-handed termination rules on Blizzard servers remain unverified. Treat the normal score race, pregame countdown, duration estimates from addons, elapsed tournament clock, node timers, and post-match exit timer as separate fields. Blizzard lists a 12-minute Blitz limit under Warsong Gulch and Twin Peaks. Its Arathi Basin section gives objective timings. A 40-minute Classic finish at a steady one base is arithmetic from the award schedule. [Classic official rules](https://bnetcmsus-a.akamaihd.net/cms/template_resource/2OYRK2FDRI6S1599689519696.pdf), [Blizzard Blitz rules](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl), [Retail end screen at 13:35](https://www.youtube.com/watch?v=j26tqYzkrcI&t=815s)

The checked Classic reconstruction ends its normal Arathi Basin update at the resource threshold. It has a separate shared, configurable early termination path that starts counting when a team falls below its minimum population. The same codebase uses distinct pre-start and post-result timers. The 2011 study describes observed matches typically lasting under half an hour. That observation is useful for comparison with sustained typical holdings and mid-match turnovers. [Classic node logic](https://github.com/cmangos/mangos-classic/blob/2c1eee6537e071e46c4fcc96446a4a487777b15c/src/game/BattleGround/BattleGroundAB.cpp), [shared battleground logic](https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/BattleGround/BattleGround.cpp), [2011 thesis §3.2.2](https://www.cl.cam.ac.uk/techreports/UCAM-CL-TR-809.pdf)

The examined TBC Anniversary `BattlemasterList` row, ID 3, gives levels 20–70 and player bounds of 8–15. Its schema supplies no match-clock field. The server clock, short-handed trigger and final tie handling still require separate evidence. [BattlemasterList build 2.5.6.69546](https://wago.tools/db2/BattlemasterList/csv?build=2.5.6.69546)

Terminal UI can clamp to the target, so a final partial delta cannot establish the normal tick size. Record both teams' last stable totals, the final result, and any threshold crossing covered by the recording. Exact simultaneous-win resolution in the standard live queues is open. The modern TrinityCore reconstruction has a both-at-threshold draw condition. The Classic tournament uses a replay at the competition level. [Modern reconstruction](https://github.com/TrinityCore/TrinityCore/blob/7190ad9ed0231fe8e08ba9e8ac42bb49ebcb1c6d/src/server/scripts/Battlegrounds/ArathiBasin/battleground_arathi_basin.cpp), [Classic tournament rule](https://bnetcmsus-a.akamaihd.net/cms/template_resource/2OYRK2FDRI6S1599689519696.pdf)

## Timing evidence method

[Timing observations](timing.csv) record the first labeled one-second video sample displaying each new total. [The media manifest](media.json) gives source video times for both stills and clips. To match a full-video timestamp to a saved clip, subtract the clip's `start_seconds`. Choose multiple consecutive awards within a visible stable ownership window. Skip transitions where the map hides the score, the base count changes, or there is a camera edit that removes time. These windows measure the displayed resource cadence and leave server update jitter and partial elapsed time across ownership changes open.

## Capture, defense and graveyards

1. Staging begins behind the faction gates. The standard five nodes start neutral. Teams leave Trollbane Hall or Defiler's Den when the gate opens.
2. Interact with the stationary flag and complete the interruptible cast. A successful interaction puts the node into contested status. Alliance and Horde can each be the claimant. Visible combat interrupts can stop an interaction before it takes effect.
3. In the familiar non-Blitz sequence, a contested node settles after approximately 60 seconds if the claimant maintains control of the flag. Confirm the cast itself separately for each edition. The historical 3.2 notes say 10 → 8 s and the 4.1 notes say 8 → 7 s. A modern Blitz announcement compares standard 6 s to Blitz 4 s. A Classic guide quotes 8 s for its coverage, so the present Classic cast duration merits a direct cast-bar sample.
4. Assaulting an owned node takes it out of the original owner's scoring pool. A reclick by the last full owner during the contest can restore occupancy immediately and count as a defense. Flipping a never-settled node changes the claimant and starts a new contest. These transition details agree with the Classic guide and reconstruction.
5. An occupied node contributes to future team resource ticks and provides its faction a nearby respawn. Death, release, the graveyard wait, and resurrection are distinct from score ticks. Period research records 30 s group resurrection waves and fallback to the faction start when that faction has no scoring nodes. A 2015 Blizzard hotfix states 25 seconds in Rated Arathi Basin at that patch.

[Classic state and map guide](https://www.wowhead.com/classic/guide/arathi-basin-battleground-strategy-wow-classic), [CMaNGOS behavior](https://github.com/cmangos/mangos-classic/blob/2c1eee6537e071e46c4fcc96446a4a487777b15c/src/game/BattleGround/BattleGroundAB.cpp), [3.2 change](https://www.wowhead.com/classic/news/patch-3-2-call-of-the-crusade-review-112530), [4.1 changes](https://news.blizzard.com/en-us/article/2657803/patch-4-1-rise-of-the-zandalari-updated-5-2), [Blitz changes](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl), [period movement study](https://www.microsoft.com/en-us/research/wp-content/uploads/2010/11/WowGroupMovement.pdf), [Rated resurrection hotfix](https://worldofwarcraft.blizzard.com/en-us/news/16561637/603-hotfixes-february-17)

## Power-ups and progression

The Classic archival guide illustrates Berserking, Restoration, and Speed. Berserking is a one-minute buff with +30% damage dealt, +10% damage received and +10% size in that guide. Restoration recovers 10% of health and mana per second for up to 10 seconds, with interruption on attacking or being attacked, and describes the historical pet happiness interaction. Speed is +100% movement for 10 seconds. The Wrath reconstruction has one pickup position per node and selects a type there. Its object reuse is useful placement evidence. A guaranteed order and exact current respawn duration would need observation. [Archived pickup screenshots and descriptions](https://archivecraft.com/townhall/pvp/battlegrounds/arathi-basin/), [AzerothCore setup](https://github.com/azerothcore/azerothcore-wotlk/blob/master/src/server/game/Battlegrounds/Zones/BattlegroundAB.cpp)

The published Blitz pool includes Shield of Protection (50% max-health shield for 45 s), Into the Shadows (stealth and +100% movement for 30 s), Rune of Frequency (+50% cooldown rate for 30 s), and Shadow Sight (stealth and invisibility detection for 12 s). The announcement applies these power-ups across several Blitz maps. Individual Basin spawn slots still need recording. [Blizzard Blitz announcement](https://news.blizzard.com/en-us/article/24010909/get-ready-for-the-battleground-blitz-brawl)

Honor, reputation, marks, and achievements have separate queues, thresholds and patch history. Classic uses The League of Arathor (Alliance, faction ID 509) and The Defilers (Horde, 510). The historical quartermasters are Samuel Hawke and Rutherford Twing, at the Arathi Highlands entrances near Refuge Pointe and Hammerfall. The archived reward list includes potions, consumables, alliance-specific equipment sets, and exalted gear. Look up Take Five Bases, Control Five Bases and Arathi Basin Perfection by edition. Old 1,600 achievement text remained visible alongside a later 1,500 HUD. [Classic launch](https://news.blizzard.com/en-us/article/23320961/wow-classic-arathi-basin-now-available), [period reward and access list](https://archivecraft.com/townhall/pvp/battlegrounds/arathi-basin/), [retail achievement report](https://us.forums.blizzard.com/en/wow/t/arathi-basin-perfection-achievement/234559)

## Other versions

Frozen Arathi Blizzard uses the five objectives with snow, reduced visibility, and largely frozen water. The changed cross-lake surface affects route choice. Comp Stomp introduced game-controlled opponents on the remaster. Midnight Training Grounds also names Arathi Basin among its AI opponent maps. The Forever terrain viewer documents its own beta build. Keep ratings, rewards, objective cadence and asset fidelity scoped to their respective sources. [Frozen Brawl](https://news.blizzard.com/en-us/article/20564524/jump-into-this-week-s-pvp-brawl), [Comp Stomp](https://news.blizzard.com/en-us/article/22927091/new-allied-races-and-more-now-live), [Midnight Training Grounds](https://news.blizzard.com/en-us/article/24244646/midnight-content-update-notes), [Forever terrain viewer](https://www.60.tools/map/terrain/529)
