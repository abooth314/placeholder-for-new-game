# Arathi Basin research archive

World of Warcraft battleground reference, researched 2026-11-16. The Classic/legacy map and the 8.1.5 Retail remaster both have five scoring objectives and two starting compounds. Scoring, match UI, and capture timing depend on the queue and patch.

## Find an answer

| Question | Start here |
| --- | --- |
| What is the winning score? How often do resources arrive? What happens at the time limit? | [Rules and timing](rules.md), [numeric rules](scoring.json), [observed HUD samples](timing.csv) |
| What does a site look like inside or out? Where are the ramps, crossings, props and graveyards? | [Location and structure atlas](atlas.md), [site and route data](layout.json) |
| Where do the named areas end? Which limits come from terrain, water, fences or collision? | [Boundary atlas and coordinates](boundaries.md), [survey records](survey.json) |
| Where are the legacy structures placed? What is inside the mine? | [TBC Anniversary client survey](offline-survey.md), [indexed asset inventory](survey-assets.json) |
| How do the player HUD, flags, map, end screen and sounds communicate state? | [HUD and sound](hud-audio.md) |
| Which screenshot or video timestamp documents a claim? | [Media manifest](media.json), [source register](sources.json) |
| What did the downloaded building archive contain? Which areas still need evidence? | [Model inspection and open questions](coverage.md) |
| Are the starts and five sites oriented correctly? Which interior furniture is active? How large are the tree families? | [2026-11-18 fidelity audit](fidelity-20261118.md), [searchable audit and dimension records](fidelity.json) |
| How closely do all water shores, banks and displayed ground planes follow the source? | [Dense local detail study](local-detail-20261118.md), [searchable local detail records](local-detail.json) |
| What do the 2019 artist's detailed stable-style, forge and mill interiors show? | [Building detail references](building-detail-20261120.md), `artist.shem-dawson-*` in [media.json](media.json) |
| What changed in the later starting-base, Mine, bridge and Forge fit? | [Coppermere fidelity continuation](crossing-forge-continuation-20261120.md) |

Run these commands from the repository root with Python 3. Each match includes the local file and section or record ID. The search works with the drive unplugged.

```powershell
python docs/arathi-basin/search.py "gold mine" "interior"
python docs/arathi-basin/search.py "tick" --edition classic --json
python docs/arathi-basin/search.py --id site.blacksmith --json
python docs/arathi-basin/search.py "invisible wall" --edition tbc-anniversary --json
python docs/arathi-basin/search.py --id boundary.area.gold-mine --json
python docs/arathi-basin/search.py --id legacy-asset.190519 --json
python docs/arathi-basin/search.py --id placement.599003 --media-root "D:\Battleground Research\Arathi Basin" --json
python docs/arathi-basin/search.py --verify
python docs/arathi-basin/search.py --verify --media-root "D:\Battleground Research\Arathi Basin"
```

`sources.json` owns source IDs and provenance. `media.json` owns local file paths, frame times, clip origins and hashes. `layout.json` owns site, structure and route IDs. `scoring.json` owns queue-specific scoring values and verification status. `presentation.json` has world-state and sound IDs. `models.json` has remaster model-space bounds and portal vertices. `survey.json` has client-build observations, boundary coordinates, structure groups and audio metadata. `survey-assets.json` indexes each distinct legacy terrain-placed asset, including its placement IDs and counted locations. The Markdown adds orientation and context. Use `timing.csv` to check the measured score changes against a recording. A null value records a gap or an inapplicable field.

Search accepts all words in a query, ranks exact names and aliases first, and displays the referenced document or record. The edition filter searches records tagged for that queue. ID lookup returns the entire record, including its external source and media IDs where available. Individual `placement.<id>` lookups read the survey placement table when the drive is mounted. Asset searches and named-area coordinates are available offline. `--verify` checks cross-references and, when media are mounted, file sizes and SHA-256 hashes.

## Drive layout

The repo holds text and indexes. Photos, video samples, the approved building archive, and its inspection outputs live under [D:\Battleground Research\Arathi Basin](<D:/Battleground Research/Arathi Basin>). Manifest paths are relative to that folder. When the drive is unplugged, use each entry's source link and timestamp. If Windows assigns a different letter, supply the new root to `--media-root`.

These are research references for the existing prototype. Source material, game coordinates, and images describe the WoW battleground. The prototype's map geometry, simulation, and procedural asset contracts are in [Architecture](../ARCHITECTURE.md), [Geometry](../GEOMETRY.md), and [Recipes](../RECIPES.md).
