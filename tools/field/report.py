"""Verify a checks.py panel and make an offline, self-contained scorecard."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import statistics

from checks import PARTITIONS, ROLES, sha
from receipts import CONTROLS, comparisons, coverage


NAMES = ("Swordsman", "Archer", "Cleric", "Arcanist", "", "Oathkeeper", "Infiltrator")
PROBES = ("Skip", "Effects", "Cover", "Floor", "Route", "View")
SWEEPS = ("Close", "Forward", "Regional", "Wide")


def load_panel(folder, models=None):
    manifest = json.loads((folder / "manifest.json").read_text())
    summary = json.loads((folder / "summary.json").read_text())
    split = PARTITIONS.index(manifest["partition"])
    command = manifest["command"]
    base = int(command[command.index("--seed")+1])
    if manifest.get("seed", base) != base:
        raise ValueError("Base seed differs from the invocation")
    if models:
        for r in ROLES:
            if sha(models / f"role-{r}.field") != manifest["model_sha256"][str(r)]:
                raise ValueError(f"Checkpoint changed for role {r}")
    if len(manifest["cases"]) != len(summary) or set(summary) != {t[0] for t in manifest["cases"]}:
        raise ValueError("Incomplete panel")
    panel = {}
    for task, role, offset, count in manifest["cases"]:
        if not re.fullmatch(r"[a-z0-9-]+", task):
            raise ValueError("Invalid task name")
        path = folder / (task+".jsonl")
        payload = path.read_bytes()
        if hashlib.sha256(payload).hexdigest() != summary[task]["sha256"]:
            raise ValueError(f"Changed results for {task}")
        rows = [json.loads(line) for line in payload.splitlines()]
        if len(rows) != summary[task]["cases"]:
            raise ValueError(f"Unexpected length for {task}")
        for row in rows:
            if (row["seed"] >> 30 != split or manifest["banks"][str(row["role"])] != row["bank"] or
                    row.get("information", {}).get("unbound") or row.get("updates") or row.get("missed") or
                    row.get("teacher") or row.get("missed_native_decisions") or row.get("accepted_training_updates") or
                    row.get("teacher_actions_executed") or row.get("recurrent_continuity_max_error") or
                    not row.get("continuity", True) or
                    ("banks" in row and row["banks"] != manifest["banks"])):
                raise ValueError(f"Unqualified {task} result")
            if "-spar" in task:
                enemy = row["opponent"]
                if (enemy["missed"] or enemy["updates"] or enemy["information"]["unbound"] or
                        enemy["banks"] != manifest["rivals"]):
                    raise ValueError(f"Unexpected rival for {task}")
        identity = coverage(task, rows, ROLES if role=="all" else (int(role),),
                            base + 100000*offset, count, split)
        if identity != summary[task].get("start_sha256"):
            raise ValueError(f"Deployment changed for {task}")
        panel[task] = rows
    comparisons(summary)
    return manifest, panel


def group(rows, key):
    result = defaultdict(list)
    for row in rows:
        result[key(row)].append(row)
    return result


def rate(a, b):
    return f"{a}/{b}" if b else "—"


def avg(values):
    return round(statistics.mean(values), 1)


def wins(rows):
    w = sum(row["passed"] for row in rows)
    l = sum(row["scores"][0] < row["scores"][1] if row["kind"] == "contest"
            else bool(row["alive"][1] and not row["alive"][0]) for row in rows)
    return w, len(rows)-w-l, l


def split_intervention(task):
    for suffix in CONTROLS:
        if task.endswith(suffix):
            return task.removesuffix(suffix), suffix[1:]
    return task, ""


def dashboard(header, panel):
    cards, sections = [], []
    def card(label, value, note):
        cards.append(dict(label=label, value=value, note=note))

    def table(label, note, columns, rows):
        if rows:
            sections.append(dict(label=label, note=note, columns=columns.split("|"), rows=rows))

    def join(*keys):
        return [row for key in keys for row in panel.get(key, [])]

    def both(prefix, rival=""):
        return join(prefix+rival, prefix+"-reverse"+rival)

    def count(rows, field):
        return sum(bool(x[field]) for x in rows)

    def pool(criteria):
        return [row for task, batch in panel.items() if criteria(task) for row in batch]

    def totals(rows, key):
        return sum(row["score"][key] for row in rows)

    def standard(t):
        return not split_intervention(t)[1] and "-spar" not in t

    lanes = pool(lambda t: t.startswith("marks-") and standard(t) and "-armed" not in t and not
                 t.startswith(("marks-perch-","marks-drift-","marks-march-","marks-post")))
    if lanes:
        card("Free range hits", rate(totals(lanes,"hits"),totals(lanes,"resolved")),
             f'Moving targets · {totals(lanes,"in_flight")} arrows still airborne')
    if "abilities-cycle" in panel:
        skills = panel["abilities-cycle"]
        card("Ability outcomes", rate(count(skills,"outcomes"),len(skills)), "Rounds with a physical effect")
    for title, task in (("Class rotation","cross-long"),("Open skirmish","squad"),("Two posts","contest")):
        rows = both(task)
        if rows:
            card(title, " · ".join(map(str,wins(rows))), "Wins · draws · losses against Lua")
    if "paired" in panel:
        pairs = group([x for x in panel["paired"] if x["experiment"].startswith("memory")],lambda x:x["pair_key"])
        if any(len(v)!=2 for v in pairs.values()):
            raise ValueError("A history has no paired counterpart")
        card("Opposite cues",rate(sum(all(x["passed"] for x in v) for v in pairs.values()),len(pairs)),
             "Both decisions correct after the delay")

    names = {"strafe":"Lateral run","crossing":"Long crossing","sprint":"Sprint","uphill":"Uphill",
             "downhill":"Downhill","evade":"Reversals","cover":"Behind cover"}
    entries = []
    for name,label in names.items():
        rows = join("marks-"+name)
        if not rows:
            continue
        control = join("marks-"+name+"-nolead")
        steady = join("marks-"+name+"-steady")
        entries.append([label,len(rows),round(min(x["target_metres"] for x in rows),1),
                        round(avg(x["target_peak_speed"] for x in rows),1),
                        totals(rows,"attempts"),totals(rows,"hits"),totals(rows,"misses"),totals(rows,"in_flight"),
                        totals(rows,"moving_hits"),rate(totals(control,"hits"),totals(control,"resolved")),
                        rate(totals(steady,"hits"),totals(steady,"resolved"))])
    table("Bow range","12 seconds per lane. Moving impacts require target speed above 0.25 m/s at damage. "
          "The final columns remove velocity from aim or recent motion history from the controller on the same starts.",
          "Lane|Runs|Min m|Mean peak m/s|Fired|Hits|Misses|In flight|Moving hits|No lead|No history",entries)
    def bow_rows(prefix, names):
        entries=[]
        for key,label in names:
            task="marks-"+prefix+key
            rows=join(task)
            if not rows:
                continue
            def impacts(batch):
                return rate(totals(batch,"hits"),totals(batch,"resolved"))
            shots=[v for row in rows for v in row["launches"]]
            far=[bands[4] for row in rows if "flights" in row for bands in row["flights"][0].values()]
            entries.append([label,rate(sum(x["score"]["hits"]>0 for x in rows),len(rows)),
                            avg(x["pilot_metres"] for x in rows),avg(x["target_metres"] for x in rows),
                            avg(x["separation"] for x in shots) if shots else "—",
                            len(shots),impacts(rows),rate(sum(x["hit"] for x in far),sum(x["resolved"] for x in far)),
                            totals(rows,"in_flight"),impacts(join(task+"-nolead")),impacts(join(task+"-nocarry"))])
        return entries
    columns="Lane|Runs with hits|Archer m|Target m|Mean range m|Fired|Hits / resolved|At ≥32 m|In flight|No lead|No carry input"
    table("Long approaches","Movement is free. Range is measured at release. The same deployments are used with "
          "target or shooter velocity disconnected from aim.",columns,bow_rows("",[
          ("distant","Distant"),("distant-uphill","Distant uphill"),("distant-downhill","Distant downhill"),
          ("approach","Approaching"),("retreat","Retreating"),("brake","Stop and go")]))
    table("Fixed shooting line","Only the shooter is anchored. Angular control, draw, release, travel time "
          "and target movement remain physical. A run counts once if any shot hits.",columns,bow_rows("perch-",[
          ("short","Short"),("mid","Medium"),("level","Long"),("uphill","Uphill"),("downhill","Downhill"),
          ("deep","Deep"),("sprint","Sprint"),("evade","Reversals"),("brake","Stop and go")]))
    equipment=[]
    for task,label in (("perch-watch-mid","Post · medium"),("perch-watch","Post · long"),
                       ("perch-watch-deep","Post · deep"),("perch-watch-armed","Equipped · long"),
                       ("perch-watch-armed-deep","Equipped · deep"),("perch-armed-level","Moving · long"),
                       ("perch-armed-deep","Moving · deep"),("perch-armed-sprint","Moving · sprint"),
                       ("distant-armed","Free · distant"),("sprint-armed","Free · sprint"),
                       ("crossing-armed","Free · crossing")):
        rows=join("marks-"+task)
        if not rows:
            continue
        shots=[v for r in rows for v in r["launches"]]
        equipment.append([label,len(rows),sum(r["score"]["hits"]>0 for r in rows),
                          avg(r["pilot_metres"] for r in rows),avg(r["target_metres"] for r in rows),
                          avg(v["separation"] for v in shots) if shots else "—",
                          totals(rows,"hits"),sum(r["score"].get("shielded",0) for r in rows),
                          totals(rows,"misses"),totals(rows,"in_flight"),
                          rate(totals(rows,"hits"),totals(rows,"resolved"))])
    table("Equipment and release timing","The first five lanes keep both bodies still. The next three "
          "move an equipped target past a stationary archer. The last three allow free movement. "
          "All six equipment sets rotate. Shield blocks count as resolved arrows with zero hits.",
          "Lane|Runs|Hit runs|Archer m|Target m|Range m|Hits|Blocks|Misses|In flight|Accuracy",equipment)
    table("Shooting on the move","The first eight lanes impose sideways stick input. The last two allow "
          "ordinary movement. Fixed targets stay still. No carry input removes the shooter's velocity connections "
          "from aim while arrows retain their launch physics.",columns,bow_rows("",[
          ("drift-post-short","Fixed · short"),("drift-post","Fixed · medium"),("drift-post-deep","Fixed · far"),
          ("drift-post-uphill","Fixed · uphill"),("drift-post-downhill","Fixed · downhill"),
          ("drift-crossing","Crossing"),("drift-sprint","Sprint"),("drift-evade","Reversals"),
          ("post","Free · fixed target"),("post-deep","Free · far fixed target")]))
    table("Advancing and retreating","Forward and backward stick intervals alternate throughout each round. "
          "The archer controls its own aim, draw and release. Trials must show physical travel in both directions.",
          columns,bow_rows("march-",[("post-mid","Fixed · medium"),("post","Fixed · far"),
          ("post-deep","Fixed · deep"),("post-uphill","Fixed · uphill"),("post-downhill","Fixed · downhill"),
          ("crossing","Crossing"),("sprint","Sprint"),("evade","Reversals")]))
    entries = []
    for task, rows in panel.items():
        if task.split("-")[0] not in ("contacts","distractors","foundation","tracking") and not task.startswith("marks-strafe"):
            continue
        entries.append([task,len(rows),sum(x["damage"]>0 for x in rows),
                        sum(x["moving_ticks"]>0 and x["target_metres"]>.05 for x in rows),
                        sum(x["score"]["moving_hits"]>0 for x in rows),
                        totals(rows,"attempts"),rate(totals(rows,"projectile_hits"),totals(rows,"resolved"))])
    table("Tracking and search","Primary damage is per episode. Moving hits can be on any hostile. "
          "Primary motion counts actual displacement. Interventions use matched deployments.",
          "Task|Runs|Primary damaged|Primary moved|Any moving hit|Attempts|Impacts / resolved", entries)
    entries = []
    for suffix,label in (("","Policy"),("-wide","Always wide"),("-passive","Passive only"),("-nosense","No probes")):
        rows = join("contacts-broad"+suffix)
        if not rows or not all("predicted_footprint_cost" in x for x in rows):
            continue
        entries.append([label,len(rows),sum(x["first_seen"] is not None for x in rows),
                        sum(x["requests"] for x in rows),sum(sum(x["sweep_requests"]) for x in rows),
                        sum(x["native_sweeps"] for x in rows),round(avg(x["footprint_cost"] for x in rows),3),
                        sum(x["candidate_checks"] for x in rows),totals(rows,"projectile_hits")])
    table("Sweep use","Matched starts in the broad search drill. Each accepted sweep contributes its squared "
          "radius divided by 160². Footprint is the mean total per episode. Candidate checks count work "
          "before visibility filtering. Neither figure measures elapsed time.",
          "Condition|Runs|Saw target|Predicted|Issued|Accepted|Footprint|Checks|Hits", entries)
    entries = []
    for task in ("mixed","live"):
        for r,rows in group(panel.get(task,[]),lambda v:v["role"]).items():
            entries.append([task,NAMES[r],len(rows),sum(x["damage"]>0 for x in rows),
                            totals(rows,"moving_hits"),round(totals(rows,"hp_restored"),1),count(rows,"dead")])
    table("Mixed practice","A healing action can help without damaging the primary target.",
          "Drill|Role|Runs|Primary damaged|Moving hits|HP restored|Deaths",entries)
    if "abilities-cycle" in panel:
        def ability(x):
            return (x["role"],x["ability"])
        tests = [group(join("abilities-cycle"+tail),ability) for tail in ("","-noskill","-nosense")]
        entries = []
        for (role,name), rows in sorted(tests[0].items()):
            entries.append([NAMES[role],name.removeprefix("core:").replace("_"," ").title(),len(rows),
                            *[count(rows,k) for k in ("opportunities","choices","casts","outcomes")],
                            *[count(tests[i][role,name],"outcomes") if tests[i] else "—" for i in (1,2)]])
        table("Skill windows","Each figure counts rounds, including early deaths. The last two columns count "
              "physical outcomes with the skill scorer disconnected or detailed queries suppressed.",
              "Role|Ability|Runs|Possible|Chosen|Cast|Outcome|No skill|No probes",entries)

    entries=[]
    for side in ("clean","left","right"):
        for intervention in ("","-nosense","-conceal","-nosurvey"):
            rows = join("triage-"+side+intervention)
            if not rows:
                continue
            entries.append([side,{"":"Normal","-nosense":"No queries","-conceal":"Harm flag hidden",
                                  "-nosurvey":"Focus only"}[intervention],
                            len(rows),sum(any(x["answers"]) for x in rows),sum(all(x["answers"]) for x in rows),
                            count(rows,"harmful_replies"),
                            count(rows,"purify_requests"),count(rows,"wrong_requests"),count(rows,"cast_tick"),
                            count(rows,"same_packet_changes")])
    table("Choosing a patient","Two wounded allies have identical starts across three conditions. Only the listed "
          "side needs Purify. Cast means the native cooldown started and the debuff disappeared in the same step. "
          "The last column counts rounds where removing only the harmful-effect bit from the same input would "
          "have suppressed a correct request. Only the original decision is executed.",
          "Affected side|Condition|Runs|Any reply|Both checked|Harm seen|Requested|Wrong|Cast|Changed",entries)
    for rival in ("","-spar"):
        opponent = "frozen rival" if rival else "Lua"
        matrix = both("cross-long",rival)
        if matrix:
            def versus(x):
                return next(p["role"] for p in x["start"] if p["team"]==1)
            by_role = group(matrix,lambda row:row["role"])
            entries = []
            for r,rows in sorted(by_role.items()):
                match = group(rows, versus)
                entries.append([NAMES[r], *[" / ".join(map(str,wins(match[j]))) if match[j] else "—" for j in ROLES],
                                " / ".join(map(str,wins(rows)))])
            table("Matchups against "+opponent,"Read across for the selected role. Each cell shows wins / draws / "
                  "losses across both sides in the six-class rotation. Same-role draws count as draws.",
                  "Pilot|"+"|".join(NAMES[r] for r in ROLES)+"|All",entries)
        entries = []
        for label,task in (("Mirrors","duel-long"),("Rotation","cross-long"),("Three a side","squad-trio"),
                           ("Open","squad"),("Wall","squad-wall"),("Far","squad-range"),
                           ("Open · 40 s","squad-long"),("Wall · 40 s","squad-wall-long"),("Far · 40 s","squad-range-long"),
                           ("Two posts","contest"),("Two posts · trio","contest-trio")):
            rows = both(task,rival)
            if not rows:
                continue
            score = task.startswith("contest")
            lead = sum(min(x["alive"])>0 and x["hp"][0]>x["hp"][1] for x in rows)
            result = [avg(row["scores" if score else "hp"][side] for row in rows) for side in (0,1)]
            entries.append([label,len(rows),*wins(rows),"—" if score else lead,*result,
                            *[avg(row["healing"][side] for row in rows) for side in (0,1)]])
        table("Battle outcomes against "+opponent,"Elimination is required in fights. HP leads at timeout are "
              "shown separately. Post contests use the actual score. A 40 s replay extends the same 24 s start.",
              "Format|Runs|W|D|L|Ahead at time|Our HP or pts¹|Their HP or pts¹|Our heals¹|Their heals¹",entries)
    entries = []
    for task,label in (("cross-long","Different roles"),("duel-long","Same role")):
        if not both(task,"-noexchange"):
            continue
        for control in ("","-noexchange"):
            rows=both(task,control)
            if task.startswith("cross"):
                rows=[x for x in rows if x["role"]!=next(p["role"] for p in x["start"] if p["team"]==1)]
            if not rows:
                continue
            calls=sum(sum(row["signals"]) for row in rows)
            entries.append([label,"Weights off" if control else "Normal",len(rows),*wins(rows),calls,
                            avg(x["damage"][0] for x in rows),avg(x["hp"][0] for x in rows)])
    table("Adapting to equipment","Matched Lua opponents and starts. The control removes the response to "
          "visible equipment. Cues count observations even when those weights are disconnected. Rotating "
          "opponents that duplicate the pilot's own role are omitted from the different-role comparison.",
          "Matchup|Response|Runs|W|D|L|Cues|Damage¹|HP left¹",entries)
    entries = []
    for task,description in (("squad","Open"),("contest","Two posts")):
        for suffix,label in (("","Normal"),("-noformation","Team layer off"),("-pvp","Battleground stealth")):
            rows=both(task,suffix)
            if not rows or "cadence" not in rows[0]:
                continue
            decisions=sum(r["information"]["decisions"] for r in rows)
            changes=sum(r["cadence"]["engage_travel"] for r in rows)
            entries.append([description,label,len(rows),*wins(rows),round(100*changes/decisions,2),
                            sum(r["use_requests"] for r in rows),sum(r["use_accepted"] for r in rows),
                            sum(r["information"]["off_focus_probes"] for r in rows)])
    table("Team decisions","Same spawns from both directions. The disabled layer removes the formation, posture, "
          "target opportunity and plan commitment corrections. Battleground stealth uses the native PvP detection "
          "rules. Changes count direct switches between fighting and traveling per 100 decisions. Off-focus "
          "counts predicted probes concerning a different actor than the final command target.",
          "Format|Condition|Runs|W|D|L|Changes|Use requests|Accepted|Off-focus",entries)
    entries = []
    for name in ("defense","recover","split","hold","reinforce"):
        rows = join(name)
        if rows:
            entries.append([name,len(rows),count(rows,"passed"),*[sum(row[k] for row in rows)
                            for k in ("defended","interrupted","captured","use_requests","use_accepted")]])
    table("Objective drills","Success requires full control and no active enemy assault at cutoff. "
          "The first two drills additionally require a defense or interruption.",
          "Exercise|Runs|Passed|Defended|Interrupted|Captured|Use requests|Accepted",entries)

    entries = []
    for key,label in (("run","Open"),("wall","Behind a wall"),("return","Dropped home flag")):
        task="relay-"+key
        rows=join(task)
        if not rows:
            continue
        control=join(task+"-norelay")
        complete=[r for r in rows if r["passed"]]
        entries.append([label,len(rows),count(rows,"take"),count(rows,"returned"),count(rows,"dropped"),
                        count(rows,"score_points"),len(complete),rate(count(control,"passed"),len(control)),
                        round(avg(x["loaded_metres"] for x in complete),1) if complete else "—",
                        round(avg(x["delivered"]/30 for x in complete),1) if complete else "—"])
    table("Flag runs","Individual runs through the native flag rules without live opponents. A pass needs a "
          "scored delivery without a drop. The last course also requires a friendly return. The control "
          "disables the flag readout on the same starts. Means use completed runs.",
          "Course|Runs|Took|Returned|Dropped|Scored|Passed|No readout|Carried m|Time s",entries)
    entries = []
    for task,name,condition in (("contest-flags","Open",""),("contest-flags","Open without escort","-noescort"),
                                ("contest-flags-trio","Three a side",""),("contest-flags-trio","Trio without escort","-noescort"),
                                ("contest-flags-wall","Wall",""),("contest-flags-wall","Wall without escort","-noescort"),
                                ("contest-flags","Open without either readout","-norelay")):
        rows=both(task,condition)
        if rows:
            def events(team,key):
                return sum(e["team"]==team and e["kind"]==key for r in rows for e in r["events"])
            entries.append([name,len(rows),*wins(rows),*[events(t,key) for t in (0,1)
                            for key in ("flag_take","flag_return","flag_delivery")]])
    table("Flag contests","Both orientations against scripted opponents. Teams win on deliveries. "
          "Interacting with a flag starts a possession. Only reaching a valid home stand awards a point.",
          "Field|Runs|W|D|L|Took|Returned|Scored|Lua took|Lua returned|Lua scored",entries)

    entries=[]
    for task,name in (("contest-flags","Open"),("contest-flags-trio","Three a side"),("contest-flags-wall","Wall")):
        for condition in ("","-noescort"):
            observations=[r["escort"] for r in both(task,condition) if "escort" in r]
            if not observations:
                continue
            def total(k,i=None):
                return sum(o[k] if i is None else o[k][i] for o in observations)
            entries.append([name+(" · without escort" if condition else ""),total("observed"),
                            total("thief"),total("selected_thief",1),total("runner"),total("near_runner",1),
                            total("carrying",1),total("carrying",2)])
    table("Flag decisions","One observation per pilot decision with a ranked flag objective. "
          "A carrier is identified only when both the flag and the linked actor are in a fresh, visible observation. "
          "Protection counts engagement near a friendly carrier. These counts cannot establish intent.",
          "Field|Decisions|Saw thief|Engaged thief|Saw runner|Engaged near runner|Carried in combat|Carried in transit",entries)

    entries = []
    for name,rows in group(join("micro"),lambda x:x["scenario"]).items():
        entries.append([name, len(rows),count(rows,"passed"),
                        *[rate(count(rr,"passed"),len(rr)) for r in ROLES if (rr:=[x for x in rows if x["role"]==r])]])
    table("Tactical scenarios","The native task oracle judges movement and objective execution for each role.",
          "Scenario|Runs|Passed|"+"|".join(NAMES[r] for r in ROLES),entries)
    defenses=[x for x in join("micro") if x["scenario"]=="defend-post" and
              "opposing_channel_interruptions" in x["physical"]]
    entries=[]
    for role,items in sorted(group(defenses,lambda x:x["role"]).items()):
        cases=[x["physical"] for x in items]
        entries.append([NAMES[role],len(items),count(items,"passed"),
                        sum(x["opposing_channel_interruptions"]>0 for x in cases),
                        sum(x["opposing_assaults"]>0 for x in cases),
                        sum(x["native_defended_events"]>0 for x in cases),
                        sum(x["captured_all_required_sites"] for x in cases)])
    table("Defense timing","The strict task requires a completed defense channel. An interrupted enemy channel can "
          "prevent the initial assault, leaving no defense channel to complete. Each count is the number of games "
          "with the stated outcome. Interruption alone says nothing about its cause.",
          "Class|Runs|Strict pass|Interrupted|Assaulted|Defended|Held at end",entries)
    entries = []
    for (treatment,delay),rows in sorted(group(join("paired"),lambda x:
            (x["experiment"][:-1],x["actual_neutral_delay_decisions"])).items()):
        entries.append([treatment, delay,len(rows),count(rows,"passed"),
                        *[rate(count(rr,"passed"),len(rr)) for r in ROLES if (rr:=[x for x in rows if x["role"]==r])]])
    table("Cue retention","Opposite cue histories share the current observation at release. Delay is in policy "
          "decisions. Reset and swap interventions are restricted to the training split.",
          "History|Delay|Runs|Passed|"+"|".join(NAMES[r] for r in ROLES), entries)

    sensors = pool(lambda t:standard(t) and "-long" not in t and t not in ("micro","paired"))
    sensors = [x for x in sensors if "information" in x and "probe_requests" in x]
    if sensors:
        def number(k,i):
            return sum(x["information"].get(k,[0]*6)[i] for x in sensors)
        requests = [sum(x["probe_requests"][i] for x in sensors) for i in range(6)]
        entries = [[PROBES[i],number("eligible",i),number("predicted",i),requests[i],number("ready_frames",i)]
                   for i in range(1,6)]
        table("Information requests","Unmodified drills and short Lua matches only. Eligible counts available "
              "decisions. One terrain reply can contribute several ready frames.",
              "Request|Eligible|Selected|Issued|Ready frames",entries)
        entries = []
        for task in ("squad","squad-passive","squad-wide","squad-nosense","squad-noevidence","squad-noskill"):
            batch = join(task)
            if batch:
                entries.append([task,*wins(batch),*[sum(x["sweep_requests"][j] for x in batch) for j in range(4)],
                                sum(sum(x["probe_requests"]) for x in batch),
                                sum(x["information"]["unbound"] for x in batch)])
        table("Sensing controls","Same open deployment, first orientation. Disabled sweeps retain short-range "
              "passive senses. A different result by itself does not prove which request helped.",
              "Condition|W|D|L|"+"|".join(SWEEPS)+"|Probes|Unbound",entries)

    evidence = [[NAMES[r],header["model_sha256"][str(r)],header.get("opponent_sha256",{}).get(str(r),"—")]
                for r in ROLES]
    table("Model identities","SHA-256 of every immutable bank. The panel also records native bank digests per episode.",
          "Role|Field|Rival",evidence)
    return dict(cards=cards,sections=sections,partition=header["partition"],executable=header["executable"],
                episodes=sum(map(len,panel.values())),tasks=len(panel),seed=header.get("seed"))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("panel",type=Path)
    p.add_argument("--models",type=Path)
    p.add_argument("--output",type=Path,required=True)
    opt=p.parse_args()
    manifest, panel = load_panel(opt.panel,opt.models)
    report = dashboard(manifest,panel)
    report["summary_sha256"] = sha(opt.panel/"summary.json")
    template = Path(__file__).with_name("report.html").read_text(encoding="utf-8")
    payload=json.dumps(report,ensure_ascii=True,allow_nan=False,separators=(",",":")).replace("<",r"\u003c")
    if template.count("/*FIELD_DATA*/null")!=1:
        raise ValueError("Malformed report template")
    with opt.output.open("x",encoding="utf-8") as out:
        out.write(template.replace("/*FIELD_DATA*/null",payload))
    print(report["partition"],report["episodes"],"verified episode records,",len(report["sections"]),"tables")


if __name__=="__main__":
    main()
