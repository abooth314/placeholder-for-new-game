"""Scalable, context-grounded team chat corpus for bot coordination."""

from seed import call, count, message, snapshot


MAPS = ("coppermere", "rimegate")
ACTORS = ("Mira", "Kite", "Wren", "Fenn", "Joss", "Ari", "Bee", "Kestrel")
COUNTS = ("one", "two", "three", "four", "five", "six", "7", "8")

FORMS = {
    "rotate": (
        "Squad, leave {a} and take {b}.", "Let's regroup at {b} instead of {a}.",
        "Rather than pushing {a}, rotate over to {b}.", "I want us on {b} instead of {a}.",
        "Can we swing to {b} and give up on {a}?", "New objective, {b} over {a}.",
        "Drop the {a} plan and claim {b}.", "Our next move is {b}, not {a}.",
        "Forget the route to {a}, rally at {b}.", "Everybody shift from {a} to {b}.",
        "Could we abandon {a} and converge on {b}?", "Make {b} our focus rather than {a}.",
    ),
    "move": (
        "I'm moving from {a} to {b} now.", "Leaving {a}, I'll meet you at {b}.",
        "On my way to {b}, coming off {a}.", "Rotating out of {a} and toward {b}.",
        "I've started the run from {a} over to {b}.", "I'm breaking off {a} for {b}.",
        "Crossing from {a} to reinforce {b}.", "I just left {a}, heading for {b}.",
        "I'll be at {b} shortly, moving from {a}.", "My rotation is underway from {a} to {b}.",
        "I'm peeling away from {a} and joining {b}.", "I'm committed to the {b} route from {a}.",
    ),
    "incoming": (
        "Scout report: {n} enemies are bearing down on {b}.", "I see {n} closing on {b} from {a}.",
        "Heads up squad, {n} are pushing into {b}.", "Enemy group of {n} is moving toward {b}.",
        "We have {n} hostiles approaching {b}.", "Eyes on {b}: {n} attackers are on the way.",
        "They are sending {n} toward {b} right now.", "I spotted {n} making a run for {b}.",
        "{b} is about to be contested by {n}.", "Incoming pressure at {b}, count is {n}.",
        "A pack of {n} is rotating onto {b}.", "Enemy reinforcements, roughly {n}, are bound for {b}.",
    ),
    "follow": (
        "Squad, follow {name} to {b}, they're leading the rotation.", "Stay with {name} as they head toward {b}.",
        "Take {name}'s route into {b}, everyone.", "Let's trail {name} over to {b}.",
        "Follow her to {b}, she has the safe path.", "Go with him to {b} before the route closes.",
        "Keep on {name}'s heels and meet at {b}.", "Our lead is {name}, follow them into {b}.",
        "Squad, move with {name} toward {b}.", "Stick with that guard and go to {b}.",
        "Trail that bot heading for {b}.", "Use {name}'s line and rally at {b}.",
    ),
    "cover": (
        "{name}, hold the approach to {b} while we rotate.", "Can {name} guard {b} for the squad?",
        "{name}, stay on {b} and watch the crossing.", "We need {name} covering {b} until we arrive.",
        "Please keep {b} safe, {name}.", "{name}, defend the route into {b}.",
        "Could you watch {b}, {name}, while the rest move?", "{name}, anchor {b} and call any pressure.",
        "Squad request: {name} guard {b}.", "{name}, keep eyes on {b} for us.",
        "Leave {name} at {b} to protect the approach.", "Can you hold {b} a little longer, {name}?",
    ),
    "support": (
        "I'm pinned at {b}, squad, send help.", "Could someone reinforce us at {b}?",
        "Need a {role} at {b} right away.", "Can a {role} reach {b} and stabilize this?",
        "We're losing control of {b}, please rotate support.", "Any ally free to help hold {b}?",
        "Squad, I need backup on {b}.", "Can somebody peel over to {b} for me?",
        "We're outnumbered at {b}, more help would matter.", "Please send a {role} to {b}, we're low.",
        "Requesting reinforcements at {b} before they break through.", "I can't hold {b} solo, who can join?",
    ),
    "clear": (
        "I swept {b}, no enemies in sight.", "{b} is clear from what I can see.",
        "No hostile presence at {b} right now.", "The squad can move through {b}, it looks empty.",
        "I checked {b} and found nobody there.", "All quiet at {b}, safe for this moment.",
        "There are no enemies holding {b}.", "Just confirmed {b} is clear.",
        "The route at {b} has no visible threats.", "No one is contesting {b} at the moment.",
        "I walked the site, {b} is clear.", "We can safely approach {b} for now.",
    ),
    "threat": (
        "I saw an infiltrator waiting near {b}.", "Possible rogue hiding around {b}, watch it.",
        "There's a stealth threat camping {b}.", "Squad, a sneak is lurking at {b}.",
        "I suspect an infiltrator posted up at {b}.", "Careful entering {b}, a rogue is there.",
        "Enemy stealth spotted by {b}.", "A stealther may be waiting at {b}.",
        "I caught movement near {b}, looks like a rogue.", "Don't walk into {b} alone, infiltrator sighting.",
        "Possible infiltrator concealed around {b}.", "A hidden enemy is watching {b}, likely a rogue.",
    ),
    "noise": (
        "The new grass around {b} looks great.", "I was joking about pushing {b} earlier.",
        "The screenshot of {b} has nice lighting.", "That path near {b} has a good view.",
        "Last night we sent everyone to {b}, remember?", "If they ever attack {b}, we'd need a plan.",
        "My frame rate dipped while I stood at {b}.", "The name {b} is fun to say.",
        "I said 'help at {b}' in the tutorial yesterday.", "Would {b} look better with snow?",
        "The bot's animation at {b} is funny.", "I'm reading the patch notes while standing near {b}.",
    ),
}

MODES = {"rotate": 2, "move": 3, "incoming": 3, "follow": 3, "cover": 2,
         "support": 2, "clear": 2, "threat": 2, "noise": 2}
ROLE_KEYS = ("cleric", "infiltrator", "catapult", "archer")


def _context(family, mode, name, a, b, serial, alias_a, alias_b):
    if family == "rotate":
        if mode == 0:
            return {}
        return {"history": [message(f"hist.{serial}", name, f"Maybe we take {alias_a} first.", 1800)]}
    if family == "move":
        if mode == 0:
            return {"cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]}
        if mode == 1:
            old = message(f"hist.{serial}", name, f"I'm heading toward {alias_a}.", 2400, "bot")
            return {"history": [old], "cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]}
        return {}
    if family == "incoming":
        if mode == 0:
            return {}
        return {"cues": [{"actor": name, "kind": "sighting", "site": b if mode == 1 else a}]}
    if family == "follow":
        if mode == 0:
            return {"cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}], "participants": [name]}
        if mode == 1:
            old = message(f"hist.{serial}", name, f"I'm leaving {alias_a} and heading to {alias_b}.", 1600, "bot")
            return {"participants": [name], "history": [old]}
        other = ACTORS[(ACTORS.index(name) + 1) % len(ACTORS)]
        return {"cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a},
                          {"actor": other, "kind": "heading", "site": b, "from_site": a}],
                "participants": [name, other]}
    if family == "cover":
        return {"participants": [name], "cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]} if mode else {"participants": [name]}
    if family == "support":
        return {"cues": [{"actor": "You", "kind": "ping", "site": b}]} if mode else {}
    if family == "clear":
        if not mode:
            return {}
        old = message(f"hist.{serial}", name, f"I saw trouble by {alias_b} earlier.", 2600)
        return {"history": [old]}
    if family == "threat":
        if not mode:
            return {}
        old = message(f"hist.{serial}", name, f"{alias_b} looked empty on my last pass.", 2600)
        return {"history": [old]}
    if family == "noise":
        return {"cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]} if mode else {}
    return {}


def rows(catalog, rng, limit=300000):
    """Yield a bounded, diverse shard across the two training maps."""
    if limit <= 0:
        return
    serial = 0
    emitted = 0
    maps = {map_id: list(catalog.maps[map_id]) for map_id in MAPS}

    def emit(map_id, group, text, answer, tags, context, speaker="You", source="player"):
        nonlocal serial, emitted
        if emitted >= limit:
            return None
        serial += 1
        emitted += 1
        ident = f"teacher.bots.large.{serial}"
        return snapshot(ident, group, map_id, text, answer, ["teacher", "bot_coordination", "large", *tags],
                        speaker=speaker, source=source, **context)

    # Two-clause squad turns are emitted first so every requested shard includes
    # independent clause labels, even when its budget is small.
    multi_forms = (
        ("Scout report: {n} enemies are advancing on {b}. {name}, guard {a} for the squad.", "incoming_cover"),
        ("Squad, take {b} instead of {a}. Follow {name} to {b}.", "rotate_follow"),
        ("I'm moving from {a} to {b} now. {name}, hold {a} while I move.", "move_cover"),
        ("An infiltrator is waiting at {b}. Could a healer support {a}?", "threat_support"),
    )
    for map_id in MAPS:
        sites = maps[map_id]
        pairs = [(a, b) for a in sites for b in sites if a != b]
        rng.shuffle(pairs)
        for ti, (form, kind) in enumerate(multi_forms):
            for a, b in pairs:
                aa, bb = catalog.maps[map_id][a][0], catalog.maps[map_id][b][0]
                for ni, name in enumerate(ACTORS):
                    n = COUNTS[(ni + ti) % len(COUNTS)]
                    text = form.format(a=aa, b=bb, name=name, n=n)
                    if kind == "incoming_cover":
                        number = int(n) if n.isdecimal() else COUNTS.index(n) + 1
                        answers = [call("report.incoming", site=b, count=count(number)), call("request.cover", site=a, actor=name)]
                        context = {"participants": [name]}
                    elif kind == "rotate_follow":
                        answers = [call("plan.rotate", site=b, instead_of=a), call("request.follow", actor=name, site=b)]
                        context = {"participants": [name], "cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]}
                    elif kind == "move_cover":
                        answers = [call("commitment.move", site=b, from_site=a), call("request.cover", site=a, actor=name)]
                        context = {"participants": [name], "cues": [{"actor": name, "kind": "heading", "site": b, "from_site": a}]}
                    else:
                        answers = [call("report.threat", site=b, role="infiltrator"), call("request.support", site=a, role="cleric")]
                        context = {}
                    row = emit(map_id, f"teacher.bots.large.multiclause.{ti}", text, answers,
                               ["multi_clause", kind], context, speaker=name,
                               source="bot" if kind == "move_cover" else "player")
                    if row is not None:
                        yield row
                    if emitted >= limit:
                        return

    # Round-robin template rounds keep all families represented under a fixed
    # budget. A shuffled full route list in every map/round exposes every site.
    families = tuple(FORMS)
    max_forms = max(len(forms) for forms in FORMS.values())
    for ti in range(max_forms):
        for family in families:
            if ti >= len(FORMS[family]):
                continue
            form = FORMS[family][ti]
            modes = MODES[family]
            for map_id in MAPS:
                sites = maps[map_id]
                pairs = [(a, b) for a in sites for b in sites if a != b]
                rng.shuffle(pairs)
                for a, b in pairs:
                    for actor_i, name in enumerate(ACTORS):
                        n = COUNTS[(actor_i + ti) % len(COUNTS)]
                        role_key = ROLE_KEYS[(actor_i + ti) % len(ROLE_KEYS)]
                        role_word = catalog.roles[role_key][0]
                        aa, bb = catalog.maps[map_id][a][(ti + actor_i) % len(catalog.maps[map_id][a])], catalog.maps[map_id][b][(ti + actor_i) % len(catalog.maps[map_id][b])]
                        for mode in range(modes):
                            rendered = form.format(a=aa, b=bb, name=name, n=n, role=role_word)
                            if "{a}" not in form:
                                lead = {
                                    "incoming": f"From {aa}, ", "follow": f"From {aa}, ",
                                    "cover": f"As I leave {aa}, ", "support": f"Coming from {aa}, ",
                                    "clear": f"After walking from {aa}, ", "threat": f"On my way from {aa}, ",
                                    "noise": f"While walking from {aa}, ",
                                }.get(family, "")
                                rendered = lead + rendered[:1].lower() + rendered[1:] if lead else rendered
                            text = rendered
                            if family == "rotate":
                                answer = call("plan.rotate", site=b, instead_of=a)
                            elif family == "move":
                                answer = call("commitment.move", site=b, from_site=a)
                            elif family == "incoming":
                                number = int(n) if n.isdecimal() else COUNTS.index(n) + 1
                                answer = call("report.incoming", site=b, count=count(number))
                            elif family == "follow":
                                pronoun = "{name}" not in form
                                answer = call("inconclusive") if pronoun and mode != 0 else call("request.follow", actor=name, site=b)
                            elif family == "cover":
                                answer = call("request.cover", site=b, actor=name)
                            elif family == "support":
                                answer = call("request.support", site=b, role=role_key) if "{role}" in form else call("request.support", site=b)
                            elif family == "clear":
                                answer = call("report.clear", site=b)
                            elif family == "threat":
                                answer = call("report.threat", site=b, role="infiltrator")
                            else:
                                answer = call("no_action")
                            context = _context(family, mode, name, a, b, serial + 1, aa, bb)
                            if family == "move":
                                context.update(speaker=name, source="bot")
                            tags = [family, f"template_{ti}", f"context_{mode}"]
                            group = f"teacher.bots.large.{family}.{ti}"
                            row = emit(map_id, group, text, [answer], tags, context,
                                       speaker=context.pop("speaker", name if family not in {"follow", "cover"} else "You"),
                                       source=context.pop("source", "player"))
                            if row is not None:
                                yield row
                            if emitted >= limit:
                                return
