"""Write deterministic synthetic starter shards and a separately authored challenge set."""

import argparse
from collections import defaultdict
from contextlib import ExitStack
from itertools import product
import json
from pathlib import Path
import random

from chat import HERE, OUTPUT, output_path
from data import Catalog, VERSION


PHRASES = {
    "incoming": ("inc {place} {n}", "{n} inc {place}", "{n} incoming at {place}", "{place} has {n} coming in",
                 "{n} are headed for {place} now", "eyes up {place}, {n} moving on you",
                 "got {n} enemies coming toward {place}", "there's {n} making for {place}",
                 "{place} watch out, {n} pushing", "spotted {n} on the way to {place}",
                 "{n} hostiles headed straight for {place}", "{place} about to get hit by {n}"),
    "range": ("maybe {n}–{hi} coming to {place}", "{place} inc {n} to {hi} i think",
              "looks like {n}-{hi} moving toward {place}", "between {n} and {hi} headed to {place}",
              "heads up {place}, could be {n}–{hi} on approach"),
    "threat": ("rogue camping at {place}", "i saw a rogue hiding around {place}", "careful, stealth at {place}",
               "possible infiltrator sitting on {place}", "{place} has a rogue lurking",
               "think there's a stealther waiting at {place}", "{place} isn't safe, rogue there"),
    "support": ("need help at {place}", "{place} needs backup", "help me at {place}",
                "anyone free to help at {place}?", "could use a hand holding {place}",
                "we're pinned at {place}, need support", "please back me up at {place}",
                "{place} could use reinforcements", "send some help my way at {place}",
                "{place} i'm getting rolled, anyone near?", "can one of you peel over to {place}",
                "losing {place} fast, could use a body here", "spare anyone for {place} pls",
                "I'm alone on {place} and can't hold this, help", "{place} struggling, come back me up"),
    "healer": ("need a healer at {place}", "can a cleric come help at {place}?",
               "heals pls at {place}", "priest needed on {place}", "can we get a healer over to {place}",
               "low hp at {place}, get a cleric here"),
    "clear": ("all clear at {place}", "{place} looks clear now", "nobody at {place} anymore",
              "no enemies left at {place}", "nothing on {place} as far as i can see", "{place} is clear",
              "checked {place}, it's empty", "walked through {place}, zero hostiles",
              "turns out {place} is quiet right now", "we swept {place}, nobody here"),
    "rotate": ("let's get {place} instead of {other}", "switch to {place}, skip {other}",
               "leave {other} and take {place}", "we should go {place} over {other}",
               "how about {place} rather than {other}?", "{other} can wait, let's push {place}",
               "drop {other} for {place}", "forget about {other}, let's rotate to {place}",
               "go for {place}, leave {other} alone", "we can trade {other} for {place}"),
    "push": ("let's take {place}", "can we rotate to {place}?", "go {place} together",
             "i think we should push {place}", "team go for {place}", "let's regroup on {place}"),
    "move": ("heading {place} from {other}", "on my way to {place} from {other}",
             "I'm leaving {other} for {place}", "{other} to {place}, moving now",
             "going to {place}, just left {other}", "starting at {other}, heading toward {place}"),
    "cover": ("{name}, cover {place}", "watch {place} please {name}", "{name} hold the approach at {place}",
              "could you guard {place}, {name}?", "{name} keep an eye on {place}", "{name} please stay and defend {place}",
              "can you babysit {place} a bit {name}", "{name} stay posted at {place}", "can {name} watch {place}"),
    "follow": ("follow {name} toward {place}", "everyone follow {name} to {place}",
               "stick with {name} heading to {place}", "go with {name} over to {place}",
               "take {name}'s lead to {place}", "follow {name}"),
    "noise": ("{place} looks great with the new grass", "that path near {place} looks pretty",
              "did anyone change the lighting at {place}?", "my fps dropped at {place}",
              "i like the name {place}", "anyone getting dinner after this?",
              "what's everyone's favorite class", "nice match last night", "brb phone",
              "i need help with my settings, i'm standing at {place}", "i said 'push {place}' last round",
              "we used to send {n} to {place} every game", "the guide says 'inc {place} {n}' is the syntax",
              "if we ever lost {place} we'd need help, hypothetical though", "imagine a rogue camping at {place} lol",
              "is {place} a better name than {other}?", "the {place} screenshot has {n} pixels of fog",
              "i misread {place} as {other} on the scoreboard", "do we have a screenshot of {other} from {place}?",
              "i need {n} more frames from {place} for the report", "last match {place} got hit so hard",
              "when do the devs plan to redo {place}?", "is {place} open on every map or just this one?",
              "how do you ping {place} without opening the map?", "i was joking about attacking {place} before",
              "how cool would it be if {place} had a catapult", "they should make {place} easier to see at night",
              "nice call about {place}, that was a good fight", "my character keeps sliding near {place}"),
    "visible_noise": ("{name}'s run animation looks different", "are you on push to talk, {name}?",
                      "why does {name}'s character glow at {place}?", "i used to follow {name} every match",
                      "good to see you, {name}", "{name} are you streaming?", "who changed {name}'s name?",
                      "my minimap shows {name} headed toward {place}, is that icon new?",
                      "{name} has the coolest cloak at {place}", "why are the shadows on {name} weird at {place}"),
    "follow_cue": ("follow them to {place}", "stick with that guard", "follow that bot",
                   "let's go with her", "trail him for a bit", "go with that healer"),
    "support_cue": ("need backup here", "could use a healer over here", "help me out here please",
                    "can anyone get to me?", "somebody come over here", "i need a hand holding this spot"),
    "edit_site": ("I mean {place}", "meant {place} sorry", "oops wrong spot, {place}",
                  "correction, {place}", "my call was for {place}", "rather {place} my bad",
                  "typo on the site, {place}", "{place} is where i meant"),
    "edit_count": ("actually {n}", "only {n} now", "make that {n}", "count was {n}, my bad",
                   "correction, {n} coming", "{n} instead on that call", "sorry, i counted {n}",
                   "wait i can only see {n}", "just {n} bodies after a closer look", "my count is down to {n}"),
    "edit_both": ("I mean {place}, {n} incoming", "correction for my call, {n} at {place}",
                  "my last call should be {n} at {place}", "make that {place}, only {n}"),
    "unknown_count": ("actually no idea how many", "don't know how many after all", "unsure how many tbh"),
    "clear_count": ("forget the count", "remove the count on my call", "scratch the count"),
    "retract": ("nvm", "never mind", "ignore my call", "scratch my last report", "cancel that warning",
                "false alarm", "disregard my last call", "take back what i just reported", "scratch that",
                "withdraw the last thing i called", "please ignore that warning", "call that off, i misread it"),
    "report_context_noise": ("my keyboard ate that last line", "brb someone at the door",
                             "that call would be a funny loading screen tip", "we should check the replay after",
                             "i read it as {n} fps for a second", "sry typo in the guide, not the call",
                             "why does {place} flash orange on the map?", "I thought gm meant good morning",
                             "not sure what the numbers mean in chat", "how do you clear an old callout in settings"),
    "ambiguous": ("need help over there", "go there instead", "someone get to that spot",
                  "i meant the other one", "can someone cover the place we talked about"),
}
PLAYERS = ("Sam", "Ari", "Bee", "Kestrel", "Mira", "Kite", "Fenn", "Joss")


def call(kind, **fields):
    return {"kind": kind, **fields}


def count(low, high=None):
    return {"min": low, "max": high if high is not None else low}


def message(id, speaker, text, age=None, source="player"):
    row = {"id": id, "speaker": speaker, "text": text, "source": source}
    if age is not None:
        row["age_ms"] = age
    return row


def snapshot(id, group, map_id, text, answers, tags, **context):
    source = context.pop("source", "player")
    speaker = context.pop("speaker", "You")
    return {"schema_version": VERSION, "id": id, "group": group, "map": map_id,
            "message": message(f"{id}.m", speaker, text, source=source),
            "answers": answers, "tags": list(tags), **context}


def report(id, owner, site, n, origin, age):
    return {"id": id, "owner": owner, "revision": 1, "site": site, "count": count(n),
            "message_id": origin, "age_ms": age}


def patch(report_id, *, site=None, n=None, op=None):
    changes = []
    if n is not None:
        changes.append({"field": "count", "op": "set", "value": count(n)})
    elif op:
        changes.append({"field": "count", "op": op})
    if site:
        changes.append({"field": "site", "op": "set", "value": site})
    return call("report.patch", report=report_id, changes=changes)


def generated(catalog, map_ids, per_family, seed):
    rng = random.Random(seed)
    for map_id in map_ids:
        sites = catalog.maps[map_id]
        targets = list(sites)
        for family, phrases in PHRASES.items():
            seen = set()
            if family in {"ambiguous", "unknown_count", "clear_count", "retract", "support_cue", "follow_cue"}:
                cap = min(per_family, 160)
            else:
                cap = per_family
            for _ in range(cap * 12):
                if len(seen) >= cap:
                    break
                phrase_index = rng.randrange(len(phrases))
                phrase = phrases[phrase_index]
                # Keep template families independent of split and map.
                group = f"seed.{family}.{phrase_index}"
                site, other = rng.sample(targets, 2)
                place = rng.choice(sites[site])
                alt = rng.choice(sites[other])
                n = rng.randrange(1, 10)
                name = rng.choice(PLAYERS)
                hi = n + rng.randint(1, 4)
                number_text = rng.choice([str(n), "one two three four five six seven eight nine".split()[n - 1]])
                text = phrase.format(place=place, other=alt, n=number_text, hi=hi, name=name)
                if rng.random() < .15:
                    text = text.lower()
                if rng.random() < .08:
                    text = text.upper()
                i = len(seen)
                id = f"seed.{map_id}.{family}.{i}"
                tag = [family, "synthetic"]
                context = {}
                if family == "incoming":
                    answer = call("report.incoming", site=site, count=count(n))
                elif family == "range":
                    answer = call("report.incoming", site=site, count=count(n, hi))
                elif family == "threat":
                    answer = call("report.threat", site=site, role="infiltrator")
                elif family == "support":
                    answer = call("request.support", site=site)
                elif family == "healer":
                    answer = call("request.support", site=site, role="cleric")
                    # The lexical role is part of the gold answer, including shorthand.
                elif family == "clear":
                    answer = call("report.clear", site=site)
                    if i % 2 == 0:
                        prior = message(f"{id}.prev", name, f"inc {place} {n}", 3100)
                        context["history"] = [prior]
                        context["reports"] = [report("other", name, site, n, prior["id"], 3100)]
                elif family == "rotate":
                    answer = call("plan.rotate", site=site, instead_of=other)
                elif family == "push":
                    answer = call("plan.rotate", site=site)
                elif family == "move":
                    answer = call("commitment.move", site=site, from_site=other)
                    context.update(source="bot", speaker=name,
                                   cues=[{"actor": name, "kind": "heading", "site": site, "from_site": other}])
                elif family == "cover":
                    answer = call("request.cover", site=site, actor=name)
                    context["participants"] = [name]
                    if i % 3 == 0:
                        context["cues"] = [{"actor": name, "kind": "heading", "site": site, "from_site": other}]
                elif family == "follow":
                    answer = call("request.follow", actor=name, **({"site": site} if "{place}" in phrase else {}))
                    context["cues"] = [{"actor": name, "kind": "heading", "site": site, "from_site": other}]
                elif family == "follow_cue":
                    answer = call("request.follow", actor=name, **({"site": site} if "{place}" in phrase else {}))
                    context["cues"] = [{"actor": name, "kind": "heading", "site": site, "from_site": other}]
                    if i % 4 == 0:
                        context["cues"].append({"actor": "Wren", "kind": "heading", "site": site, "from_site": other})
                        answer = call("inconclusive")
                        tag.append("ambiguous_actor")
                elif family == "support_cue":
                    answer = call("request.support", site=site, **({"role": "cleric"} if "healer" in phrase else {}))
                    context["cues"] = [{"actor": "You", "kind": "ping", "site": site}]
                    if i % 4 == 0:
                        context["cues"].clear()
                        answer = call("inconclusive")
                        tag.append("missing_site")
                elif family == "noise":
                    answer = call("no_action")
                    tag.append("hard_negative" if "{place}" in phrase else "ordinary_chat")
                elif family == "visible_noise":
                    answer = call("no_action")
                    context["cues"] = [{"actor": name, "kind": "heading", "site": site, "from_site": other}]
                    tag.append("hard_negative")
                elif family == "ambiguous":
                    answer = call("inconclusive")
                    if i % 2 == 0:
                        context["cues"] = [{"actor": name, "kind": "heading", "site": site},
                                           {"actor": "Wren", "kind": "ping", "site": other}]
                else:
                    origin = message(f"{id}.prev", "You", f"inc {alt} {hi}", 3800)
                    context["history"] = [origin, message(f"{id}.aside", name, rng.choice(
                        ("nice", "brb one sec", "copy", "still respawning", f"anything at {place}?")), 1600)]
                    report_ids = [f"r{value}" for value in rng.sample(range(1, 60), 3)]
                    own, teammate, older = report_ids
                    reports = [report(own, "You", other, hi, origin["id"], 3800)]
                    if i % 3 == 0:
                        reports.append(report(teammate, name, other, 2, context["history"][1]["id"], 1600))
                        tag.append("same_site_other_owner")
                    if family == "edit_site":
                        answer = patch(own, site=site)
                    elif family == "edit_count":
                        answer = patch(own, n=n)
                    elif family == "edit_both":
                        answer = patch(own, site=site, n=n)
                    elif family in ("unknown_count", "clear_count"):
                        answer = patch(own, op="set_unknown" if family == "unknown_count" else "clear")
                    elif family == "report_context_noise":
                        answer = call("no_action")
                        tag.append("hard_negative")
                    elif i % 5 == 0:
                        reports.clear()
                        context["history"] = [message(f"{id}.aside", "You", "does anyone want a rematch?", 1600)]
                        answer = call("no_action" if phrase_index < 2 else "inconclusive")
                        tag.append("no_report")
                    elif i % 5 == 1:
                        reports.append(report(older, "You", site, n, f"{id}.older", 4100))
                        context["history"].insert(0, message(f"{id}.older", "You", f"inc {place} {n}", 4100))
                        answer = call("inconclusive")
                        tag.append("ambiguous_reference")
                    else:
                        answer = call("report.retract", report=own)
                    rng.shuffle(reports)
                    context["reports"] = reports
                key = (text.casefold(), tuple((m["speaker"], m["text"]) for m in context.get("history", [])),
                       tuple((r["owner"], r["site"], r["count"]["min"]) for r in context.get("reports", [])),
                       tuple((cue["actor"], cue["site"]) for cue in context.get("cues", [])))
                if key in seen:
                    continue
                seen.add(key)
                yield snapshot(id, group, map_id, text, [answer], tag, **context)


def challenges():
    """Use independent wording and scenes so a held-out phrase is more than an alias swap."""
    case = 0

    def row(map_id, text, answers, *tags, **context):
        nonlocal case
        case += 1
        return snapshot(f"challenge.{case}", f"challenge.{case}", map_id, text, answers,
                        ("challenge", *tags), **context)

    for map_id, a, b, c, first, second, third in (
        ("coppermere", "lumber_mill", "gold_mine", "blacksmith", "LM", "GM", "BS"),
        ("rimegate", "driftstone", "emberdeep", "pinewatch", "Driftstone", "Emberdeep", "Pinewatch"),
        ("timberline", "moonwood_tunnel", "ember_ramp", "ember_flag", "moon tun", "ember ramp", "ember room"),
    ):
        start = message("m100", "You", f"inc {first} 5", 4200)
        aside = message("m102", "Mira", "anyone have audio?", 1100)
        active = report("r17", "You", a, 5, "m100", 4200)
        history = [start, aside]
        single = {"history": history, "reports": [active]}
        yield row(map_id, f"I mean {second}", [patch("r17", site=b)], "edit", "interleaved", **single)
        yield row(map_id, "nvm", [call("report.retract", report="r17")], "retract", "interleaved", **single)
        yield row(map_id, f"oops meant {second}, counted three", [patch("r17", site=b, n=3)], "edit_both", **single)
        yield row(map_id, "wait, only saw four", [patch("r17", n=4)], "edit_count", **single)
        yield row(map_id, "sorry don't know how many", [patch("r17", op="set_unknown")], "edit_count", **single)
        yield row(map_id, "scratch the count then", [patch("r17", op="clear")], "edit_count", **single)
        yield row(map_id, "nvm", [call("inconclusive")], "ambiguous_reference",
                  history=[start, message("m101", "You", f"inc {second} 3", 3900), aside],
                  reports=[active, report("r21", "You", b, 3, "m101", 3900)])
        yield row(map_id, "nvm", [call("no_action")], "hard_negative",
                  history=[message("m100", "You", "where's the screenshot button?", 1300)])
        yield row(map_id, "scratch that warning", [call("report.retract", report="r17")], "same_site_other_owner",
                  history=[start, message("m102", "Mira", f"6 in toward {first}", 1300)],
                  reports=[active, report("r22", "Mira", a, 6, "m102", 1300)])
        yield row(map_id, f"new info: {first} is empty now", [call("report.clear", site=a)], "contradiction",
                  history=[message("m100", "Mira", f"inc {first} 5", 1900)],
                  reports=[report("r17", "Mira", a, 5, "m100", 1900)])
        yield row(map_id, f"{third} has a lovely skyline", [call("no_action")], "hard_negative")
        yield row(map_id, f'we wrote "send 3 to {first}" in the playtest notes', [call("no_action")], "hard_negative", "quote")
        yield row(map_id, f"if they ever attack {third} we'll need backup", [call("no_action")], "hard_negative", "conditional")
        yield row(map_id, f"what class were you on at {first} last night?", [call("no_action")], "hard_negative")
        yield row(map_id, "hit the other spot instead?", [call("inconclusive")], "ambiguous_site",
                  cues=[{"actor": "Mira", "kind": "ping", "site": a}, {"actor": "Kite", "kind": "ping", "site": b}])
        yield row(map_id, f"can i get somebody with heals over at {second}", [call("request.support", site=b, role="cleric")], "support")
        yield row(map_id, f"they're making a run at {third}, six of them", [call("report.incoming", site=c, count=count(6))], "incoming")
        yield row(map_id, f"spotted 2–4 angling for {first}. Mira cover {third} please",
                  [call("report.incoming", site=a, count=count(2, 4)), call("request.cover", site=c, actor="Mira")],
                  "multi_clause", participants=["Mira"])
        yield row(map_id, f"looks like a rogue is waiting by {second}", [call("report.threat", site=b, role="infiltrator")], "threat")
        yield row(map_id, f"rather than running {second} let's grab {first}", [call("plan.rotate", site=a, instead_of=b)], "rotate")
        yield row(map_id, f"follow Mira through to {third}", [call("request.follow", actor="Mira", site=c)], "follow",
                  history=[message("m100", "Mira", f"from {first}, I'm heading {third}", 2500, "bot")],
                  cues=[{"actor": "Mira", "kind": "heading", "site": c, "from_site": a}])
        yield row(map_id, f"leaving {first} and swinging over to {third}", [call("commitment.move", site=c, from_site=a)],
                  "bot_commitment", speaker="Mira", source="bot", cues=[{"actor": "Mira", "kind": "heading", "site": c, "from_site": a}])
        yield row(map_id, "Mira's animation looks different today", [call("no_action")], "hard_negative", "visible_movement",
                  cues=[{"actor": "Mira", "kind": "heading", "site": c, "from_site": a}])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default=OUTPUT / "seed")
    parser.add_argument("--map", dest="maps", action="append")
    parser.add_argument("--per-family", type=int, default=50)
    parser.add_argument("--shard-size", type=int, default=1000)
    parser.add_argument("--seed", type=int, default=31)
    args = parser.parse_args()
    catalog = Catalog(HERE / "catalog.json")
    maps = list(dict.fromkeys(args.maps or ["coppermere", "rimegate"]))
    if set(maps) - catalog.maps.keys() or min(args.per_family, args.shard_size) < 1:
        parser.error("unknown map or invalid row count")
    out = output_path(args.out)
    if out.exists() and any(out.iterdir()):
        parser.error("use an empty --out for a new corpus")
    (out / "train").mkdir(parents=True, exist_ok=True)
    (out / "challenge").mkdir()
    n = 0
    with ExitStack() as writer:
        for i, row in enumerate(generated(catalog, maps, args.per_family, args.seed)):
            if i % args.shard_size == 0:
                writer.close()
                path = out / "train" / f"seed-{i // args.shard_size:04}.jsonl"
                stream = writer.enter_context(path.open("x", encoding="utf-8"))
            stream.write(json.dumps(row, ensure_ascii=False) + "\n")
            n += 1
    counts = defaultdict(int)
    with ExitStack() as writers:
        streams = {map_id: writers.enter_context((out / "challenge" / f"{map_id}.jsonl").open("x", encoding="utf-8"))
                   for map_id in catalog.maps}
        for row in challenges():
            streams[row["map"]].write(json.dumps(row, ensure_ascii=False) + "\n")
            counts[row["map"]] += 1
    print(f"{n} synthetic training rows and {sum(counts.values())} separate challenge rows under {out}")


if __name__ == "__main__":
    main()
