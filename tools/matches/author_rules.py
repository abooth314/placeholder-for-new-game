"""Editable authoring source for the shipped match modules.

Run explicitly after reviewing changes; the game/build never executes this file.
Geometry/placement recipes are owned separately and are not generated here.
"""
from pathlib import Path
import json

ROOT = Path(__file__).resolve().parents[2]

def write(path, value):
    path = ROOT / path
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")

def module(path, definitions):
    write(path + "/modules/matches.json", {"schema": 1, "definitions": definitions})

def definition(id, name, capabilities, numbers=None, labels=None, tables=None, **fields):
    return {"id": id, "name": name, "capabilities": capabilities,
            "numbers": numbers or {}, "labels": labels or {}, "tables": tables or {}, **fields}

coppermere = definition("coppermere:field", "Coppermere", ["control", "respawn"],
    numbers={"preparation_ticks": 300, "wave_ticks": 900, "pickup_ticks": 5400,
             "flag_reach": 4.572, "channel_drift": .45, "run_speed": 6.4008,
             "sprint_multiplier": 2, "defend_cost": 40, "attack_cost": 0},
    labels={"score": "Resources", "site_0": "Stables", "site_1": "Blacksmith", "site_2": "Farm",
            "site_3": "Lumber Mill", "site_4": "Gold Mine", "gates": "The gates are open.",
            "near_victory": "is nearing victory!", "victory": "wins the battle!"},
    tables={"starting_roles": [3,1,2,0,1,2,3,4,0,3,4,5,0,2,5],
            "opening_0": [0,0,0,1,1,1,1,1,4,4,4,4,3,3,3],
            "opening_1": [2,2,2,1,1,1,1,1,3,3,3,3,4,4,4]},
    preparation_ticks=300, wave_ticks=900,
    control={"teams": 2, "sites": 5, "cap": 2000, "warning": 1800, "channel_ticks": 240,
             "claim_ticks": 1800, "banner_ticks": 90, "award_order": "income_then_capture",
             "income_clock": "held_ticks", "lock_due_capture": False,
             "intervals": [0,360,270,180,90,30], "income": [0,10,10,10,10,30],
             "rewards": {"honor_divisor":260,"holiday_honor_divisor":160,"reputation_divisor":160,
                         "holiday_reputation_divisor":120,"reputation_amount":10,
                         "win_marks":3,"loss_marks":1,"win_honor":1}})
module("src/modes/coppermere/content", [coppermere])

tideglass = definition("tideglass:reach", "Tideglass Reach", ["control", "respawn"],
    numbers={"wave_ticks":750,"preparation_ticks":300,"channel_drift":.42},
    labels={"score":"Resources","site_0":"Lighthouse","site_1":"Waterworks","site_2":"Mines"},
    tables={"starting_roles":[3,1,0,2,4,5,1,2],"opening_0":[0,0,1,1,1,2,2,0],
            "opening_1":[2,2,1,1,1,0,0,2],"pickup_cooldowns":[2250,1950,3000]},
    preparation_ticks=300,wave_ticks=750,
    control={"teams":2,"sites":3,"cap":1500,"channel_ticks":120,"claim_ticks":900,
             "income_period_ticks":30,"limit_ticks":27000,"award_order":"capture_then_income",
             "income_clock":"periodic","lock_due_capture":True,"income":[0,2,5,30]})
module("src/modes/tideglass/content", [tideglass])

module("assets/gulch", [definition("gulch:timberline", "Timberline Gulch", ["flags","respawn"],
    numbers={"captures_to_win":3,"preparation_ticks":300,"flag_return_ticks":450,"flag_reset_ticks":360,
             "wave_ticks":945,"flag_reach":4.25,"capture_reach":3.7,"support_range":7,
             "pickup_retry_ticks":30,"notice_ticks":150,"orders_ticks":60,"sighting_ticks":240,
             "yard_retry_ticks":210,"yard_orders_ticks":60,"speed_ticks":300,"fury_ticks":1800,
             "renewal_ticks":300,"pulse_ticks":30,"speed_multiplier":2,"fury_attack":1.30,"fury_taken":1.10},
    labels={"score":"Captures","flag_0":"Moonwood flag","flag_1":"Ember flag","result":"wins Timberline Gulch!"},
    tables={"starting_roles":[5,3,0,2,1,4,0,1,2,5],"pickup_cooldowns":[4500,600,3600],
            "runners":[0,1,9],"recoverers":[0,1,2,6,8,9],"guards":[6,7]})])

module("src/modes/stormglass/content", [definition("stormglass:reach", "Stormglass Reach",
    ["control","flags","respawn"],
    numbers={"target":1500,"resource_period":60,"preparation":450,"resurrection_wave":750,
             "pickup":90,"retry":18,"auto_return":450,"delivery_reset":240,"capture_radius":12.5,
             "capture_height":3.1,"seconds_to_capture":11,"population_cap":4,"abandoned_decay_seconds":28,
             "interact_radius":3,"delivery_radius":3.9,"channel_drift":.42,"supply_radius":1.45,
             "runner_slots":3,"raider_slot":10,"wing_period_ticks":1800,"raid_depth":-20,
             "goal_spread":3.8,"signal_spread":1.65,"carrying_contact":.5,"central_contact":7},
    labels={"score":"Resources","signal":"Central signal","result":"wins Stormglass Reach!"},
    tables={"resources":[0,2,3,4,10],"delivery":[0,75,85,100,500],
            "starting_roles":[5,3,0,2,1,4,0,1,2,5,3,4,0,2,1],"pickup_cooldowns":[1350,1050,1650]})])

module("src/modes/kilnwater/content", [definition("kilnwater:narrows", "Kilnwater Narrows", ["kills","respawn"],
    numbers={"target":150,"staging":300,"clock":54000,"wave":720,"field_supplies":0,
             "kills_per_rank":10,"max_rank":14,"rank_bonus":.01,"guard_wait":600,"credit_window":360,
             "supply_wait":1650,"kill_points":1,"guard_points":1,"patrol_ticks":360},
    labels={"score":"Honorable kills","result":"wins Kilnwater Narrows!"})])

module("src/modes/cinderlock/content", [definition("cinderlock:works", "Cinderlock Works", ["carts","respawn"],
    numbers={"cap":1500,"delivery":150,"residual":60,"replacement":240,"wave":720,"prepare":300,
             "release_delay":120,"berth_open":90,"points_cast":75,"points_cooldown":240,"points_stagger":18,
             "fury_respawn":3000,"restoration_respawn":1650,"fury_duration":1140,"restoration_duration":300,
             "control_radius":9.8,"control_height":2.2,"points_reach":2.9,"meter":22500,"ownership":6750,
             "death_swing":4500,"contested_step":30,"clear_step":100,"approach_speed":2.1,"warning_margin":180},
    labels={"score":"Resources","result":"wins Cinderlock Works!"},
    tables={"opening":[0,150,60],"route_seconds":[181,234,97,153,129,129]})])

module("assets/valley", [definition("valley:rimegate", "Rimegate Valley", ["control","destruction","respawn"],
    numbers={"initial_reinforcements":160,"tower_loss":18,"captain_loss":24,"mine_income":2,
             "channel_ticks":60,"wave_ticks":270,"mine_ticks":420,"flag_reach":6.3,"guard_recovery":1350,
             "graveyard_assault":450,"tower_assault":750,"mine_assault":300,"tower_defense":.8,
             "tower_offense":.125,"opening_middle_ticks":3750},
    labels={"score":"Reinforcements","result":"wins Rimegate Valley!"},
    tables={"starting_roles":[3,2,1,0,4,5,0,3,1,2,4,0,5,1,3,4,2,0,2,3,0,1,1,4,5,0,0,1,2,5,4,3,2,1,2,1,3,4,5,0]})])

module("src/modes/saltwake/content", [definition("saltwake:strait", "Saltwake Strait",
    ["control","destruction","respawn"],
    numbers={"preparation":3600,"opening":240,"capture":1800,"resource_period":600,"resurrection_wave":900,
             "assembly":5400,"vehicle_respawn":3600,"bomb_fuse":300,"disarm":150,"supply_respawn":900,
             "target":400,"gate_penalty":50,"resource_award":1,"population_cap":40,
             "gate_health":1000,"commander_health":1800,"channel_reach":4,"channel_drift":.5},
    labels={"score":"Reinforcements","result":"wins Saltwake Strait!"})])

arena = [
    ("skirmish", "Skirmish", "Fight across the Arena with unlimited lives. Fallen fighters return after a short delay.", {}),
    ("elimination", "Elimination", "Each fighter gets one life per round. The last team standing wins, or the highest score when time expires.", {"round_seconds":300,"lives_per_fighter":1}),
    ("domination", "Domination", "Dismount and secure three posts, then hold them to score. First to 150 wins each round; unlimited lives and repeating rounds.", {"fighters_per_team":12,"round_seconds":600,"score_limit":150,"kill_points":0,"control_points":1}),
]
defaults = {"fighters_per_team":16,"round_seconds":-1,"lives_per_fighter":-1,"round_limit":-1,
            "respawn_seconds":5,"score_limit":-1,"kill_points":1,"death_points":0,"survival_wins":1,
            "randomize_team_spawns":0,"control_points":0}
module("assets/arena", [definition("arena:"+id, name, ["arena"], numbers=defaults|overrides,
    labels={"description":description,"preset_id":id}) for id,name,description,overrides in arena])

def modifier(source, value, multiplier):
    return {"source": source, "value": value, "multiplier": multiplier}

def speed(source, duration, multiplier):
    return {"id":"swiftness", "duration_ticks":duration,
            "modifiers":[modifier(source,"movement.max_speed",multiplier)]}

def fury(source, duration, attack, taken=None, exposure=None):
    modifiers = [modifier(source,"combat.damage_multiplier",attack)]
    if taken is not None:
        modifiers.append(modifier(exposure or source,"combat.damage_taken_multiplier",taken))
    return {"id":"fury","duration_ticks":duration,"modifiers":modifiers}

def renewal(duration, interrupt):
    return {"id":"renewal","duration_ticks":duration,"period_ticks":30,"first_ticks":30,
            "interrupt_on_damage":interrupt,"restore_fraction":[.10,.10,0]}

pickup_sets = {
    "src/modes/coppermere/content": [speed("coppermere:swiftness",300,2), renewal(300,True), fury("coppermere:fury",1800,1.3,1.1)],
    "src/modes/tideglass/content": [speed("tideglass:swiftness",300,1.6),renewal(240,True),fury("tideglass:fury",750,1.25,1.1)],
    "assets/gulch": [speed("gulch:speed",300,2),renewal(300,False),fury("gulch:fury",1800,1.30,1.10,"gulch:fury_exposure")],
    "src/modes/stormglass/content": [speed("stormglass:swiftness",270,1.5),{"id":"renewal","restore_fraction":[.40,.35,.55]},fury("stormglass:fury",660,1.24)],
    "src/modes/cinderlock/content": [renewal(300,False),fury("cinderlock:berserking",1140,1.30,1.10,"cinderlock:exposure")],
    "src/modes/kilnwater/content": [speed("kilnwater:swiftness",300,1.40),{"id":"renewal","restore_fraction":[.35,.35,0]}],
}
extra_numbers = {
    "src/modes/coppermere/content":{"held_site_cost":155,"claim_cost":45,"assignment_cost":29,"existing_order_credit":24,
        "defend_contact":17,"attack_contact":15,"defend_leash":20,"attack_spread":2.75},
    "src/modes/tideglass/content":{"orders_ticks":30,"goal_spread":2.8,"objective_leash":19,"objective_contact":16},
    "src/modes/saltwake/content":{"heavy_bomb_damage":400,"bomb_damage":180,"bomb_radius":3.8,"bomb_actor_damage":90,
        "vehicle_slots":10,"assault_slot":25,"hold_contact":7,"assault_contact":50},
    "assets/valley":{"preparation_ticks":300},
}
for path in set(pickup_sets) | set(extra_numbers):
    relative = path + "/modules/matches.json"
    document = json.loads((ROOT / relative).read_text(encoding="utf-8"))
    record = document["definitions"][0]
    if path in pickup_sets: record["pickups"] = pickup_sets[path]
    record["numbers"].update(extra_numbers.get(path, {}))
    if path == "assets/gulch": record["tables"]["escorts"] = [3,5]
    write(relative, document)

site_labels = {
    "src/modes/stormglass/content": ["Lumen Archive","Shattercourt","Copperwake","Saffron Spire"],
    "src/modes/saltwake/content": ["Workshop","Docks","Hangar","Quarry","Refinery","Alliance Keep","Horde Keep"],
    "assets/valley": ["Driftstone Cemetery","Icefall Cemetery","Pinebreak Cemetery","Northwatch Relief Yard",
        "Whitecap Tower","Pinewatch Tower","Slatewall Bunker","Northwatch Redoubt","Coppervein Mine",
        "Ashdrift Cemetery","Cinderwood Cemetery","Cinderhold Relief Yard","Blackfrost Tower","Emberwatch Tower",
        "Coalwall Bunker","Cinderhold Redoubt","Emberdeep Mine"],
}
for path, names in site_labels.items():
    relative = path + "/modules/matches.json"
    document = json.loads((ROOT / relative).read_text(encoding="utf-8"))
    document["definitions"][0]["labels"].update({"site_"+str(i): name for i,name in enumerate(names)})
    write(relative, document)
relative = "src/modes/cinderlock/content/modules/matches.json"
document = json.loads((ROOT / relative).read_text(encoding="utf-8"))
for group, names in {"depot":["Troll depot","Crystal depot","Lava depot","Waterfall depot"],
                     "line":["Northern cart","Eastern cart","Southern cart"],
                     "switch":["Northern points","Eastern points"]}.items():
    document["definitions"][0]["labels"].update({group+"_"+str(i):name for i,name in enumerate(names)})
write(relative, document)

# These retained, editable Lua recipes own scoring and result policy. Native
# adapters admit physical transitions and revalidate the staged counter plan.
for path in ("assets/gulch", "src/modes/stormglass/content", "src/modes/kilnwater/content",
             "src/modes/cinderlock/content", "assets/valley", "src/modes/saltwake/content"):
    relative = path + "/modules/matches.json"
    document = json.loads((ROOT / relative).read_text(encoding="utf-8"))
    document["definitions"][0]["script"] = "matches/rules.lua"
    write(relative, document)

if __name__ == "__main__":
    print("Authored match rules for eight battlefields and three Arena presets.")
