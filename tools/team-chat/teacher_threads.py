"""Contextual teacher-authored report-thread examples for the team-chat corpus."""

from seed import call, count, message, patch, report, snapshot


PLAYERS = ("Mira", "Kite", "Sam", "Ari", "Bee", "Fenn", "Joss", "Rook")

# Many independent phrasings keep this source useful beyond slot substitution.
OPENERS = (
    "I've got {n} moving on {a}", "quick eyes: {n} at {a}, coming in",
    "{n} pushing toward {a} right now", "seeing about {n} headed for {a}",
    "{a} is getting a visit from {n}", "callout, {n} closing on {a}",
    "they're rotating {n} into {a}", "looks like {n} on the way to {a}",
    "{a} watch, I count {n} inbound", "just spotted {n} angling for {a}",
    "we may have {n} coming through {a}", "heads up, {a}: {n} on the approach",
    "I make it {n} headed straight for {a}", "movement toward {a}, roughly {n}",
    "{n} bodies are drifting toward {a}", "enemy group, {n}, closing at {a}",
    "uh, {a} has {n} incoming", "can confirm {n} moving for {a}",
    "{a} is their next stop, {n} spotted", "seeing {n} cross toward {a}",
    "small group of {n} making for {a}", "{a} pressure: {n} on the road",
    "I think that's {n} headed into {a}", "{n} just peeled off toward {a}",
    "got movement, {n} at {a}", "{a}, incoming squad of {n}",
    "{n} are trying to slip into {a}", "tracking {n} as they approach {a}",
    "enemy count is {n} and destination looks like {a}", "{a} could use eyes, {n} coming",
    "I'm seeing {n} on the {a} lane", "reporting {n} near the approach to {a}",
    "{n} walking in on {a}", "looks busy at {a}: {n} enemies inbound",
    "there's a stack of {n} heading for {a}", "{a} is about to be contested by {n}",
    "just caught {n} rotating toward {a}", "enemy reinforcements, {n}, headed {a}-ward",
    "{n} coming up the path toward {a}", "marking {a}: {n} closing fast",
    "I count maybe {n} on the way to {a}", "{a} has company, at least {n} coming",
    "they're sending {n} to pressure {a}", "{n} sighted, moving in the direction of {a}",
    "the group from mid is now heading for {a}, {n} of them", "{a} inbound count: {n}",
    "not empty anymore, {n} approaching {a}", "contact, {n} making a run at {a}",
    "I see {n} trying to take {a}", "{a} lane has {n} hostiles in motion",
)
RANGES = (
    "maybe {lo} to {hi} moving on {a}", "between {lo} and {hi} are coming toward {a}",
    "{a} pressure, call it {lo}-{hi} for now", "I can only make out {lo}–{hi} near {a}",
    "looks like {lo} to {hi} headed for {a}, hard to tell", "roughly {lo}–{hi} on the {a} approach",
    "between {lo} and {hi} are pushing into {a}", "{a} has somewhere between {lo} and {hi} inbound",
    "count's fuzzy, {lo}-{hi} angling for {a}", "seeing {lo} to {hi} cross toward {a}",
)
THREATS = (
    "there's a rogue sitting on {a}", "think a sneak is tucked around {a}",
    "careful at {a}, I saw a stealther", "possible infiltrator watching {a}",
    "someone cloaked is waiting near {a}", "rogue spotted lurking by {a}",
)
EDIT_SITE = (
    "wait, that was {a} I meant", "sorry, wrong lane, {a}", "correction: send it to {a}",
    "I called the wrong spot earlier, meant {a}", "oops, the report should say {a}",
    "scratch the location on that, it's {a}", "my last call was for {a}, not the other one",
    "actually my ping was {a}", "typo in my call, {a} is the place", "hold on, I meant {a} there",
)
EDIT_COUNT = (
    "correction, count is {n}", "wait, make that {n}", "I only see {n} now",
    "sorry, I counted {n}", "turns out it's {n}, not what I said", "update that number to {n}",
    "closer look: {n} coming", "count was off, it's {n}", "make the report {n}",
    "actually {n} on that call", "my estimate is down to {n}", "I see {n} after all",
)
EDIT_BOTH = (
    "oops, {n} at {a}, not {b}", "my report should be {n} on {a}",
    "correct that to {n} heading for {a}", "wrong place and count: {n} at {a}",
    "I meant {a}, with {n} coming", "update: {n} at {a}, sorry",
)
RETRACT = (
    "false alarm on my last call", "ignore that report, I misread it", "never mind my warning",
    "take back that last sighting", "cancel the call I just made", "scratch my last report",
    "forget that one, nothing there", "retract that, bad info", "my warning was wrong, disregard it",
    "nvm, that was a friendly", "call that off please", "I want to withdraw my last call",
)
UNSURE = ("don't know how many after all", "no idea how many now",
          "unsure how many tbh", "don't know how many, lost sight", "no idea how many there")
CLEAR_COUNT = ("remove the count from that call", "scratch the count on my report",
               "forget the count I gave", "clear the count, keep the rest")
CONTEXT_CONTRASTS = (
    ("I'm not calling {a}, just asking whether the route is open", "no_action"),
    ("we're not rotating to {a}, hold where you are", "no_action"),
    ("don't send anyone to {a} on my account", "no_action"),
    ("I said {n} at {a} in the replay, not this fight", "no_action"),
    ("the note says '{n} at {a}', that's only a quote", "no_action"),
    ("if {n} show up at {a}, then maybe rotate", "no_action"),
    ("unless {a} is actually contested, stay put", "no_action"),
    ("{a} is quiet from my side, someone else may have seen more", "report.clear"),
    ("I don't see anyone at {a} right now", "report.clear"),
    ("I can't tell if that was at {a} or the other crossing", "inconclusive"),
    ("that warning could be for {a}, but I'm not sure", "inconclusive"),
    ("who was the {n} at {a} report from?", "inconclusive"),
    ("my older call mentioned {a}, this message is about the screenshot", "no_action"),
    ("{a} looks nice in the screenshot, no callout", "no_action"),
    ("I didn't say {n} were coming to {a}, I was correcting the guide", "no_action"),
    ("not {a}, I meant the far side, which one was that again?", "inconclusive"),
)


def rows(catalog, rng, per_template=32):
    """Yield deterministic-by-rng rows on the two training maps only."""
    if type(per_template) is not int or not 1 <= per_template <= 320:
        raise ValueError("per_template must be an integer from 1 to 320")
    maps = ("coppermere", "rimegate")
    sites_by_map = {m: list(catalog.maps[m]) for m in maps}
    seen = set()
    made = 0

    def emit(map_id, family, text, answer, history=(), reports=(), speaker="You"):
        # Keep same wording only when its semantic snapshot also differs.
        ctx = (map_id, text.casefold(), tuple((x["speaker"], x["text"].casefold()) for x in history),
               tuple((x["owner"], x["site"], repr(x.get("count"))) for x in reports), repr(answer))
        if ctx in seen:
            return None
        seen.add(ctx)
        group = f"teacher.threads.{family}"
        ident = f"teacher.threads.{map_id}.{len(seen)}"
        if len(ident) > 64:
            raise ValueError("teacher row id too long")
        return snapshot(ident, group, map_id, text, [answer], ["teacher", "report_thread", family],
                       speaker=speaker, history=list(history), reports=list(reports))

    # A large phrase x site x number product gives >4k distinct snapshots.
    for map_id in maps:
        sites = sites_by_map[map_id]
        for template_i, template in enumerate(OPENERS[:16]):
            for site_i, site in enumerate(sites):
                for n in (2, 3, 4, 5, 6, 7):
                    place = rng.choice(catalog.maps[map_id][site])
                    phrase = template.format(a=place, n=str(n))
                    answer = call("report.incoming", site=site, count=count(n))
                    row = emit(map_id, "incoming", phrase, answer)
                    if row: yield row
        for site_i, site in enumerate(sites):
            other = sites[(site_i + 1) % len(sites)]
            a = rng.choice(catalog.maps[map_id][site]); b = rng.choice(catalog.maps[map_id][other])
            for i, form in enumerate(RANGES):
                lo = 2 + (i % 3); hi = lo + 2 + (i % 2)
                row = emit(map_id, "incoming_range", form.format(a=a, lo=lo, hi=hi),
                           call("report.incoming", site=site, count=count(lo, hi)))
                if row: yield row
            for i, form in enumerate(THREATS):
                row = emit(map_id, "threat", form.format(a=a), call("report.threat", site=site))
                if row: yield row

            # Persistent thread: own report, teammate interleave, then a correction/retraction.
            n = 3 + site_i % 5
            owner = rng.choice(PLAYERS)
            original = message(f"teacher.threads.seed.{map_id}.{site_i}", owner,
                               f"{n} coming toward {a}", 4200)
            teammate_name = rng.choice([p for p in PLAYERS if p != owner])
            teammate = message(f"teacher.threads.side.{map_id}.{site_i}", teammate_name,
                               f"I'm still at {b}, do you need me?", 2100)
            rid = f"r{site_i % 3 + 1}"
            active = report(rid, owner, site, n, original["id"], 4200)
            for i, form in enumerate(EDIT_SITE):
                text = form.format(a=b)
                ans = patch(rid, site=other)
                row = emit(map_id, "edit_site", text, ans, (original, teammate), (active,), owner)
                if row: yield row
            for i, form in enumerate(EDIT_COUNT):
                new_n = 2 + (i % 7)
                row = emit(map_id, "edit_count", form.format(n=new_n), patch(rid, n=new_n),
                           (original, teammate), (active,), owner)
                if row: yield row
            for i, form in enumerate(EDIT_BOTH):
                new_n = 2 + (i % 6)
                row = emit(map_id, "edit_both", form.format(n=new_n, a=b, b=a), patch(rid, site=other, n=new_n),
                           (original, teammate), (active,), owner)
                if row: yield row
            for i, form in enumerate(RETRACT):
                # Some references are intentionally fuzzy when two of the speaker's reports are active.
                reports = [active]
                hist = [original, teammate]
                if i % 3 == 0:
                    second = message(f"teacher.threads.second.{map_id}.{site_i}", owner,
                                     f"also saw 2 at {b}", 3100)
                    reports.append(report("r4", owner, other, 2, second["id"], 3100))
                    hist = [original, second, teammate]
                kind = "inconclusive" if len(reports) > 1 and i % 3 == 0 else "report.retract"
                # "that one" is deliberately unresolved with two live reports;
                # "last report" means the latest own report in the ordered history.
                text = "that one, take it back" if kind == "inconclusive" else form
                target = "r4" if len(reports) > 1 and i % 3 == 1 else rid
                ans = call(kind) if kind == "inconclusive" else call(kind, report=target)
                row = emit(map_id, "retract", text, ans, hist, reports, owner)
                if row: yield row
            for i, form in enumerate(UNSURE + CLEAR_COUNT):
                if i < len(UNSURE):
                    ans = call("report.patch", report=rid,
                               changes=[{"field": "count", "op": "set_unknown"}])
                    family = "edit_unknown"
                else:
                    ans = call("report.patch", report=rid,
                               changes=[{"field": "count", "op": "clear"}])
                    family = "edit_clear"
                row = emit(map_id, family, form, ans, (original, teammate), (active,), owner)
                if row: yield row

            # Negative and ambiguous follow-ups retain live reports to defeat keyword shortcuts.
            for i, text in enumerate((f"that report was from yesterday at {a}",
                                      f'you said "{n} coming toward {a}" in the guide',
                                      f"if {a} ever gets hit we should rotate", f"is {a} open tonight?",
                                      "which call did you mean?", "there, the other one, you know")):
                kind = "no_action" if i < 4 else "inconclusive"
                row = emit(map_id, "negative", text, call(kind), (original, teammate), (active,))
                if row: yield row

            # Negation, condition, quote, and clarification contrasts with a
            # live report in view prevent report words from being sufficient.
            for phrase_i, (form, kind) in enumerate(CONTEXT_CONTRASTS):
                text = form.format(a=a, n=n)
                fields = {"site": site} if kind == "report.clear" else {}
                row = emit(map_id, "context_contrast", text, call(kind, **fields),
                           (original, teammate), (active,), owner)
                if row: yield row

            # Explicitly distinguish a named/site-specific own report from an
            # equally recent same-site report from somebody else.
            for j, other_owner in enumerate((teammate_name, PLAYERS[(site_i + 3) % len(PLAYERS)])):
                if other_owner == owner: other_owner = "Rook" if owner != "Rook" else "Mira"
                other_msg = message(f"teacher.threads.other.{map_id}.{site_i}.{j}", other_owner,
                                    f"I saw {n + 1} near {a}", 1900)
                other_report = report(f"r{5+j}", other_owner, site, n + 1, other_msg["id"], 1900)
                both = [active, other_report]
                hist = [original, teammate, other_msg]
                for text, ans in ((f"my report at {a} is the one to withdraw", call("report.retract", report=rid)),
                                  (f"{other_owner}'s call about {a} was theirs, not mine", call("no_action")),
                                  (f"undo my {a} report, leave {other_owner}'s alone", call("report.retract", report=rid))):
                    row = emit(map_id, "ownership", text, ans, hist, both, owner)
                    if row: yield row
                row = emit(map_id, "missing_target", "take back the report", call("inconclusive"),
                           [other_msg, teammate], [other_report], owner)
                if row: yield row

            # Scale contextual coverage by changing genuine state: owner,
            # pair of own reports, counts, and which location is referenced.
            for variant in range(per_template):
                v_owner = PLAYERS[variant % len(PLAYERS)]
                target_site = sites[(site_i + 1 + (variant // len(PLAYERS)) % (len(sites)-1)) % len(sites)]
                distractor_site = sites[(sites.index(target_site) + 1) % len(sites)]
                target_name = rng.choice(catalog.maps[map_id][target_site])
                distractor_name = rng.choice(catalog.maps[map_id][distractor_site])
                c1, c2 = 1 + variant % 40, 1 + (variant // 3) % 40
                hi1, hi2 = c1 + (variant % 3), c2 + ((variant + 1) % 3)
                first_id, second_id = f"r{variant % 8 + 1}", f"r{(variant + 3) % 8 + 1}"
                first_text = f"{c1} near {target_name}" if hi1 == c1 else f"{c1}-{hi1} near {target_name}"
                second_text = f"{c2} near {distractor_name}" if hi2 == c2 else f"{c2}-{hi2} near {distractor_name}"
                first_msg = message(f"teacher.threads.pair1.{map_id}.{site_i}.{variant}", v_owner,
                                    first_text, 5000 + variant)
                second_msg = message(f"teacher.threads.pair2.{map_id}.{site_i}.{variant}", v_owner,
                                     second_text, 3000 + variant)
                pair_history = [first_msg, second_msg]
                first_report = report(first_id, v_owner, target_site, c1, first_msg["id"], 5000 + variant)
                first_report["count"] = count(c1, hi1)
                second_report = report(second_id, v_owner, distractor_site, c2, second_msg["id"], 3000 + variant)
                second_report["count"] = count(c2, hi2)
                pair_reports = [first_report, second_report]
                revised = 2 + (variant + site_i) % 8
                row = emit(map_id, "paired_site_correction",
                           f"my {target_name} count is {revised} now", patch(first_id, n=revised),
                           pair_history, pair_reports, v_owner)
                if row: yield row
                row = emit(map_id, "paired_named_retract",
                           f"withdraw my report at {distractor_name}, keep the {target_name} one",
                           call("report.retract", report=second_id), pair_history, pair_reports, v_owner)
                if row: yield row
                destination = sites[(sites.index(distractor_site) + 1) % len(sites)]
                destination_name = rng.choice(catalog.maps[map_id][destination])
                row = emit(map_id, "paired_site_repair",
                           f"move my {target_name} report to {destination_name}",
                           patch(first_id, site=destination), pair_history, pair_reports, v_owner)
                if row: yield row
                row = emit(map_id, "paired_unknown_count",
                           f"don't know how many at {target_name}",
                           call("report.patch", report=first_id,
                                changes=[{"field": "count", "op": "set_unknown"}]),
                           pair_history, pair_reports, v_owner)
                if row: yield row
                row = emit(map_id, "paired_clear_count",
                           f"clear the count at {distractor_name}",
                           call("report.patch", report=second_id,
                                changes=[{"field": "count", "op": "clear"}]),
                           pair_history, pair_reports, v_owner)
                if row: yield row
                external = PLAYERS[(variant + 1) % len(PLAYERS)]
                if external == v_owner: external = PLAYERS[(variant + 2) % len(PLAYERS)]
                ext_msg = message(f"teacher.threads.pairext.{map_id}.{site_i}.{variant}", external,
                                  f"I have {c1} at {target_name}", 1800 + variant)
                row = emit(map_id, "paired_quote_negative",
                           f'{external} said "{c1} at {target_name}", and I am quoting it',
                           call("no_action"), [first_msg, second_msg, ext_msg],
                           pair_reports + [report(f"r{(variant + 5) % 8 + 1}", external, target_site,
                                                  c1, ext_msg["id"], 1800 + variant)], v_owner)
                if row: yield row

