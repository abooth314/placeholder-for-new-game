"""Reject incomplete or mismatched native panels before computing rates."""
from collections import Counter
import hashlib
import json
import math

MICRO = ("mount-long", "mount-near", None, "navigation-route", "capture",
         "capture-bait", "goal-allocation", "focus-support", "cover-reacquire", "defend-post")
TEAM = {"squad","contest","split","hold","reinforce"}
CONTROLS = ("-noaim","-passive","-wide","-nosense","-noskill","-noevidence","-nolead","-nocarry",
            "-steady","-conceal","-nosurvey","-noformation","-pvp","-noexchange","-norelay","-noescort",
            "-nosupport","-noalign","-retain","-fullscan","-fixedscan")


def sweep_coverage(task, row):
    delivered = row.get("sweep_requests", row.get("executed_sweeps", []))
    if (task.endswith("-passive") and any(delivered)) or (task.endswith("-wide") and any(delivered[:-1])):
        raise RuntimeError(f"Unexpected sweep during {task}")
    # Older records only logged policy predictions, with no accepted cost.
    if "predicted_footprint_cost" not in row:
        return
    predicted = row["scans"]
    observed = row["executed_sweeps"]
    for counts in (predicted, delivered, observed):
        if len(counts)!=4 or any(type(v) is not int or v<0 for v in counts):
            raise RuntimeError("Invalid sweep histogram")
    if (sum(observed)!=row["native_sweeps"] or sum(predicted)!=row["requests"] or
            any(a>b for a,b in zip(observed, delivered)) or
            sum(delivered)-sum(observed)>int(row["dead"])):
        raise RuntimeError("Unaccounted sweep at the game boundary")
    if not task.endswith("-passive"):
        expected = [0,0,0,sum(predicted)] if task.endswith("-wide") else predicted
        if delivered!=expected:
            raise RuntimeError("Sweep request differed from the selected intervention")
    if any(k in row for k in ("presets","predicted_shapes","accepted_shapes","resized_sweeps")):
        base=row["presets"]
        actual=row["accepted_shapes"]
        expected=row["predicted_shapes"]
        if (any(type(i) is not int or i not in range(4) for i in base) or
                [base.count(i) for i in range(4)]!=predicted or len(expected)!=len(base) or
                len(actual)!=sum(observed)):
            raise RuntimeError("Missing or invalid dynamic search records")
        for values,key in ((expected,"predicted_footprint_cost"),(actual,"footprint_cost")):
            for v in values:
                if (len(v)!=10 or not all(math.isfinite(x) for x in v) or
                        not 5.9999<=v[1]<=500.0001 or not 0<=v[0]<v[1] or
                        not all(0<w<=math.pi for w in v[2:4]) or
                        abs(math.hypot(*v[4:6])-1)>1.e-5 or not -60<=v[6]<v[7]<=60 or
                        not all(i in (0,1) for i in v[8:])):
                    raise RuntimeError("Invalid dynamic search footprint")
            if not math.isclose(row[key],sum((v[1]/160)**2 for v in values),rel_tol=2e-6,abs_tol=1e-8):
                raise RuntimeError(f"Inconsistent {key} for {task}")
        if task.endswith("-wide"):
            expected=[[0,160,math.pi,math.pi,1,0,-60,60,0,0]]*len(base)
            base=[3]*len(base)
        if [base[:len(actual)].count(i) for i in range(4)]!=observed:
            raise RuntimeError("Wrong issued search bin")
        if any(abs(v-w)>2.e-5 for a,b in zip(actual,expected) for v,w in zip(a,b)):
            raise RuntimeError("Delivered search geometry changed after prediction")
        if sum(abs(v[1]-(18,48,94,160)[i])>=.001 for i,v in zip(base,actual))!=row["resized_sweeps"]:
            raise RuntimeError("Wrong count of adjusted sweeps")
        return
    for counts, key in ((predicted,"predicted_footprint_cost"), (observed,"footprint_cost")):
        area = sum(n*(radius/160)**2 for n,radius in zip(counts,(18,48,94,160)))
        if not math.isclose(row[key],area,rel_tol=2e-6,abs_tol=1e-8):
            raise RuntimeError(f"Inconsistent {key} for {task}")


def coverage(task, rows, roles, seed, n, split):
    paired = task=="paired"
    cycle = task.startswith("abilities-cycle")
    scenarios = [(0,task)]
    if paired:
        treatments = ("memory","zero","swap") if not split else ("memory",)
        scenarios = [(0,f"{x}{i}") for x in treatments for i in (1,2)]
    elif task=="micro":
        scenarios = [(11*j,k) for j,k in enumerate(MICRO) if k]
    elif task=="relief":
        scenarios = [(11*MICRO.index("defend-post"),"defend-post")]
    elif cycle:
        scenarios = [(0,j) for j in (1,2,3)]
    if task.split("-")[0] in TEAM:
        roles = (0,)
    stride = 101 if paired or task in ("micro","relief") else 1
    expected = {(r,(split<<30)|(seed+i*stride+offset),case)
                for r in roles for i in range(n) for offset,case in scenarios}
    starts = []
    for row in rows:
        experiment = row["experiment"]
        item = row["round"] if cycle else row["scenario"] if task in ("micro","relief") else experiment
        k=(row["role"],row["seed"],item)
        if k not in expected or (not paired and experiment!=task):
            raise RuntimeError(f"{task} unexpected or repeated episode {k!r}")
        expected.remove(k)
        if task in ("micro","relief") and item=="defend-post" and "opposing_channel_interruptions" in row["physical"]:
            x=row["physical"]
            if (bool(x["opposing_channel_interruptions"])!=(x["first_opposing_interruption_seconds"] is not None)
                    or (row["passed"] and not (x["native_defended_events"] and x["captured_all_required_sites"]))):
                raise RuntimeError(f"Invalid defense timing counters {k!r}")
        if paired and (not row["pre_release_guard_passed"] or not row["pair_current_packet_qualified"]):
            raise RuntimeError(f"Memory comparison lacks its matched release {k!r}")
        if cycle:
            # An eliminated pilot stops deciding. Never drop its round, or
            # grant it an unearned success by truncating the denominator.
            end = row["death_tick"] or 240
            first = row["first_decision"]
            last = row["last_decision"]
            live = (1 <= first <= 3 and first <= last <= end <= 240 and
                    last-first == 3*(row["decisions"]-1) and
                    end-last <= (3 if row.get("death_tick") else 2))
            if (row["ticks"]!=240 or row["start_after_ticks"]>1 or not live or
                    row["information"]["decisions"]!=row["decisions"]):
                raise RuntimeError(f"Incorrect ability decision window {k!r}")
        if "information" in row:
            info=row["information"]
            if not info["decisions"] or sum(info["skill"])!=info["decisions"]:
                raise RuntimeError(f"Missing skill decisions {k!r}")
            if task.endswith("-noskill") and any(info["skill"][:-1]):
                raise RuntimeError(f"Auxiliary skill active during intervention {k!r}")
            if task.endswith("-noevidence") and info["evidence"]:
                raise RuntimeError(f"Awareness reading during intervention {k!r}")
            if task.endswith("-nosense") and any(row["probe_requests"]):
                raise RuntimeError(f"Detailed probe during intervention {k!r}")
            if task.endswith("-nosurvey") and info["survey_wins"]:
                raise RuntimeError(f"Inspection bid during intervention {k!r}")
            if "cadence" in row:
                counts=row["cadence"]
                if not 0<=counts["engage_travel"]<=counts["plan_changes"]<info["decisions"]:
                    raise RuntimeError(f"Invalid changes of plan {k!r}")
                if (sum(row["plans"])!=info["decisions"] or row["pvp_stealth"]!=("-pvp" in task)):
                    raise RuntimeError(f"Invalid team planning data {k!r}")
                if "positive_eligible" in row:
                    if (not 0<=row["in_reach_frames"]<=row["armed_frames"]<=info["decisions"] or
                            not 0<=row["closest_reach_ratio"]<=5):
                        raise RuntimeError(f"Invalid exchange distances {k!r}")
                    for allowed,called in zip(row["eligible"],row["positive_eligible"],strict=True):
                        if len(allowed)!=21 or any(not 0<=b<=a<=info["decisions"]
                                                  for a,b in zip(allowed,called,strict=True)):
                            raise RuntimeError(f"Invalid request accounting {k!r}")
        if task.startswith("triage-"):
            patient={"left":0,"right":1,"clean":-1}[task.split("-")[1]]
            if (patient != row["patient"] or row["ticks"]!=150 or row["information"]["decisions"]!=50 or
                row["same_packet_changes"]>row["harmful_replies"] or
                row["harmful_replies"]>sum(row["answers"]) or row["wrong_requests"]>row["purify_requests"] or
                ((patient<0 or task.endswith(("-nosense","-conceal"))) and row["harmful_replies"]) or
                (row["cast_tick"] and (patient<0 or not row["purify_requests"]))):
                raise RuntimeError(f"Invalid support attribution {k!r}")
        if task.startswith("contest-flags"):
            if "escort" in row:
                e=row["escort"]
                n=row["information"]["decisions"]
                if (not 0<=sum(e["selected_thief"])<=e["thief"]<=e["observed"]<=n or
                        not 0<=sum(e["near_runner"])<=e["runner"]<=e["observed"] or
                        not 0<=sum(e["carrying"])<=e["observed"]):
                    raise RuntimeError(f"Inconsistent visible carrier accounting {k!r}")
            scored=[sum(e["kind"]=="flag_delivery" and e["team"]==t for e in row["events"]) for t in (0,1)]
            if (not row["flag_rules"] or scored!=row["scores"] or
                    row["passed"]!=(scored[0]>scored[1]) or (max(scored)<3 and row["ticks"]!=1440)):
                raise RuntimeError(f"Inconsistent flag match {k!r}")
        if task.startswith("relay-"):
            points=row["score_points"]
            recovered=task.startswith("relay-return")
            if "blocked" in row and (row["blocked"]!=task.startswith("relay-wall") or
                (row["blocked"] and points and not (row["outbound"] and row["inbound"] and row["min_lateral"]>4.95))):
                raise RuntimeError(f"Missing physical wall crossing {k!r}")
            events=Counter(e[1] for e in row["events"])
            if (row["start"]["dropped"]!=recovered or not 1<=row["ticks"]<=1080 or
                    points!=events["flag_delivery"] or row["dropped"]!=events["flag_drop"] or
                    bool(row["take"])!=bool(events["flag_take"]) or
                    bool(row["returned"])!=bool(events["flag_return"]) or
                    events["flag_take"]+events["flag_return"]>row["use_accepted"] or
                    bool(points)!=bool(row["delivered"]) or (points and not
                      (0<row["take"]<row["delivered"]==row["ticks"] and row["loaded_metres"]>1 and row["carrying"])) or
                    row["passed"]!=(points==1 and not row["dropped"] and (not recovered or bool(row["returned"])))):
                raise RuntimeError(f"Unqualified flag run {k!r}")
        sweep_coverage(task,row)
        if "score" in row:
            s=row["score"]
            if not (0<=s["moving_hits"]<=s["hits"] and 0<=s["projectile_hits"]<=s["resolved"]):
                raise RuntimeError(f"Inconsistent native hit counts {k!r}")
            if task.startswith("marks-"):
                post=bool({"post","watch"}.intersection(task.split("-")))
                if "armed" in task.split("-"):
                    target=(0,1,2,3,5,6)[row["seed"]%6]
                    if row["setup"].get("target")!="field:armed-"+str(target) or s.get("shielded",-1)<0:
                        raise RuntimeError(f"Equipment mismatch on range {k!r}")
                elif row["setup"].get("target") or s.get("shielded",0):
                    raise RuntimeError(f"Equipment on a practice post {k!r}")
                if "perch" in task.split("-") and row.get("pilot_metres",1)>=.01:
                    raise RuntimeError(f"Moving firing line {k!r}")
                drift=task.startswith("marks-drift-")
                march=task.startswith("marks-march-")
                if march!=row["setup"].get("imposed_forward",False) or (march and
                        (min(row["advancing_ticks"],row["receding_ticks"])<=45 or row["pilot_metres"]<=8)):
                    raise RuntimeError(f"Unqualified forward or backward motion {k!r}")
                if post!=row["setup"].get("post",False) or drift!=row["setup"].get("imposed_footwork",False):
                    raise RuntimeError(f"Mislabeled range control {k!r}")
                if post and (row["moving_ticks"] or row["target_metres"]>=.01 or s["moving_hits"]):
                    raise RuntimeError(f"Stationary target moved {k!r}")
                if not post and (row["moving_ticks"]<=60 or row["target_metres"]<=8):
                    raise RuntimeError(f"Target motion missing {k!r}")
                if drift:
                    moved=row["lateral_ticks"]>60 and row["pilot_metres"]>8
                    if task.endswith("-motionaudit"):
                        if row.get("sidestep_qualified") is not moved:
                            raise RuntimeError(f"Missing or inconsistent sidestep measurement {k!r}")
                    elif not moved:
                        raise RuntimeError(f"Shooter sidestep missing {k!r}")
            if task.startswith("marks-") and (
                    s["attempts"] != s["resolved"]+s["in_flight"] or
                    s["resolved"] != s["hits"]+s["misses"]+s.get("shielded",0) or
                    s["hits"] != s["projectile_hits"] or s["hits"] != len(row["impacts"])):
                raise RuntimeError(f"Incomplete range motion or projectile accounting {k!r}")
        if "start" in row:
            # Remove just the intervention tag when comparing initial state.
            # Preserve every actor reference and every raw physical coordinate.
            starts.append([*k[:2],row.get("round"),row.get("ability"),row.get("setup"),
                           *(row.get(key) for key in ("start","target_start","second_start","ally_start","patient_start"))])
    if expected:
        raise RuntimeError(f"{task} missing episode {next(iter(expected))!r}")
    if cycle:
        names=Counter((row["role"],row["ability"]) for row in rows)
        if len(names)!=len(roles)*3 or set(names.values())!={n}:
            raise RuntimeError("Ability rotation did not cover three distinct skills per role")
    if starts:
        payload=json.dumps(sorted(starts),allow_nan=False,sort_keys=True,separators=(",",":")).encode()
        return hashlib.sha256(payload).hexdigest()


def comparisons(results):
    ward=[results[k]["start_sha256"] for k in results if k.startswith("triage-")]
    if len(set(ward))>1:
        raise RuntimeError("Mismatched triage deployments")
    for task, summary in results.items():
        for suffix in CONTROLS:
            if not task.endswith(suffix):
                continue
            reference = task.removesuffix(suffix)
            if reference in results:
                digest=results[reference].get("start_sha256")
                if not digest or digest!=summary["start_sha256"]:
                    raise RuntimeError(f"Unequal physical starts for {task} and {reference}")
                summary["matched_start"]=reference
