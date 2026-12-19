"""Teacher-authored team coordination conversations for bot-aware chat."""

from seed import call, count, message, snapshot


NAMES = ("Mira", "Kite", "Wren", "Fenn", "Joss", "Ari", "Bee", "Kestrel")

# Deliberately hand-written sentence forms. Template identity is retained across
# maps, while scene context below varies the referent, speaker, and history.
FORMS = {
    "rotate": (
        "Squad, leave {a} and take {b}.", "Let's regroup at {b}, {a} can wait.",
        "Rather than pushing {a}, rotate over to {b}.", "I want us on {b} instead of {a}.",
        "Can we swing to {b} and give up on {a}?", "Team, new objective: {b} instead of {a}.",
        "Drop the {a} plan, we should claim {b}.", "Our next move should be {b} over {a}.",
        "Forget the route to {a}, let's rally at {b}.", "I'd call the squad toward {b} instead of {a}.",
        "Everybody shift from the {a} push to {b}.", "The better play is to take {b}, leaving {a} alone.",
        "Could we abandon {a} and converge on {b}?", "New call: {b} first, {a} later.",
        "I say we turn off the {a} route and head for {b}.", "Let's make {b} our focus rather than {a}.",
    ),
    "move": (
        "I'm moving from {a} to {b} now.", "Leaving {a}, I'll meet you at {b}.",
        "On my way to {b}, coming off {a}.", "Rotating out of {a} and toward {b}.",
        "I've started the run from {a} over to {b}.", "I'm breaking off {a} for {b}.",
        "Crossing from {a} to reinforce {b}.", "I just left {a}, heading for {b}.",
        "I'll be at {b} shortly, moving from {a}.", "Taking the path from {a} into {b} now.",
        "My rotation is underway: {a} to {b}.", "I'm peeling away from {a} and joining {b}.",
        "Moving out of {a}, destination is {b}.", "I can cover {b}, departing {a} now.",
        "I'm committed to the {b} route from {a}.", "I'm heading across to {b} after holding {a}.",
    ),
    "incoming": (
        "Scout report: {n} enemies are bearing down on {b}.", "I see {n} closing on {b} from the east.",
        "Heads up squad, {n} are pushing into {b}.", "Enemy group of {n} is moving toward {b}.",
        "We have {n} hostiles approaching {b}.", "Eyes on {b}: {n} attackers are on the way.",
        "They are sending {n} toward {b} right now.", "I spotted {n} making a run for {b}.",
        "{b} is about to be contested by {n}.", "Incoming pressure at {b}, count is {n}.",
        "A pack of {n} is rotating onto {b}.", "They're advancing on {b}, I count {n}.",
        "{n} red marks are converging on {b}.", "Callout for the squad: {n} headed to {b}.",
        "Just saw {n} cross toward {b}.", "Enemy reinforcements, roughly {n}, are bound for {b}.",
    ),
    "follow": (
        "Squad, follow {name} to {b}, they're leading the rotation.", "Stay with {name} as they head toward {b}.",
        "Take {name}'s route into {b}, everyone.", "Let's trail {name} over to {b}.",
        "Follow her to {b}, she has the safe path.", "Go with him to {b} before the route closes.",
        "Keep on {name}'s heels and meet at {b}.", "Our lead is {name}, follow them into {b}.",
        "Squad, move with {name} toward {b}.", "Can everyone follow {name} to the {b} objective?",
        "Stick with that guard and go to {b}.", "Trail that bot heading for {b}.",
        "Let's join {name} at {b}, follow their heading.", "Move behind {name} toward {b}, not alone.",
        "Follow the healer, {name}, into {b}.", "Use {name}'s line and rally at {b}.",
    ),
    "cover": (
        "{name}, hold the approach to {b} while we rotate.", "Can {name} guard {b} for the squad?",
        "{name}, stay on {b} and watch the crossing.", "We need {name} covering {b} until we arrive.",
        "Please keep {b} safe, {name}.", "{name}, defend the route into {b}.",
        "Could you watch {b}, {name}, while the rest move?", "{name}, anchor {b} and call any pressure.",
        "Squad request: {name} guard {b}.", "{name}, keep eyes on {b} for us.",
        "Leave {name} at {b} to protect the approach.", "Can you hold {b} a little longer, {name}?",
        "{name}, cover the bridge into {b}.", "We need a guard at {b}, {name}, can you take it?",
        "{name}, don't leave {b} undefended while we rotate.", "Please stay posted at {b}, {name}.",
    ),
    "support": (
        "I'm pinned at {b}, squad, send help.", "Could someone reinforce us at {b}?",
        "Need a second body at {b} right away.", "Can a healer reach {b} and stabilize this?",
        "We're losing control of {b}, please rotate support.", "Any ally free to help hold {b}?",
        "Squad, I need backup on {b}.", "Can somebody peel over to {b} for me?",
        "We're outnumbered at {b}, more help would matter.", "Please send a cleric to {b}, we're low.",
        "Requesting reinforcements at {b} before they break through.", "Can we get support on the {b} side?",
        "I can't hold {b} solo, who can join?", "Heals and cover needed around {b}.",
        "A teammate is needed at {b} now.", "If you're free, come help defend {b}.",
    ),
    "clear": (
        "I swept {b}, no enemies in sight.", "{b} is clear from what I can see.",
        "No hostile presence at {b} right now.", "The squad can move through {b}, it looks empty.",
        "I checked {b} and found nobody there.", "All quiet at {b}, safe for this moment.",
        "There are no enemies holding {b}.", "Just confirmed {b} is clear.",
        "The route at {b} has no visible threats.", "We have a clean read at {b}: empty.",
        "No one is contesting {b} at the moment.", "I walked the site, {b} is clear.",
        "Squad update, {b} has no hostiles.", "I don't see anyone near {b}.",
        "{b} appears uncontested after my sweep.", "We can safely approach {b} for now.",
    ),
    "threat": (
        "I saw an infiltrator waiting near {b}.", "Possible rogue hiding around {b}, watch it.",
        "There's a stealth threat camping {b}.", "Squad, a sneak is lurking at {b}.",
        "I suspect an infiltrator posted up at {b}.", "Careful entering {b}, a rogue is there.",
        "Enemy stealth spotted by {b}.", "A stealther may be waiting at {b}.",
        "I caught movement near {b}, looks like a rogue.", "Don't walk into {b} alone, infiltrator sighting.",
        "Possible infiltrator concealed around {b}.", "We may have a rogue guarding {b}.",
        "My scout saw a stealth class at {b}.", "There's an infiltrator lurking on {b}.",
        "Threat call: infiltrator close to {b}.", "A hidden enemy is watching {b}, likely a rogue.",
    ),
    "noise": (
        "The new grass around {b} looks great.", "Anyone know the shortcut key for the map?",
        "I was joking about pushing {b} earlier.", "The screenshot of {b} has nice lighting.",
        "How do I change my audio settings?", "That path near {b} has a good view.",
        "Last night we sent everyone to {b}, remember?", "If they ever attack {b}, we'd need a plan.",
        "My frame rate dipped while I stood at {b}.", "The name {b} is fun to say.",
        "I said 'help at {b}' in the tutorial yesterday.", "Would {b} look better with snow?",
        "Nice match, squad, I need to adjust my controls.", "The bot's animation at {b} is funny.",
        "I'm reading the patch notes while standing near {b}.", "Could someone explain the scoreboard icons?",
    ),
}


def rows(catalog, rng, per_template=260):
    """Yield unique, candidate-representable rows on the two authored maps."""
    seen = set()
    serial = 0
    actors = NAMES
    numbers = ("two", "three", "four", "five", "six", "7", "8", "9")
    for map_id in ("coppermere", "rimegate"):
        sites = list(catalog.maps[map_id])
        # Ordered pairs make route direction meaningful. All families share a
        # stable template group across maps so splitters keep scene variants.
        for family, forms in FORMS.items():
            for ti, form in enumerate(forms):
                pairs = [(ai, bi) for ai in range(len(sites)) for bi in range(len(sites)) if ai != bi]
                # Seeded shuffle gives each site balanced exposure while avoiding
                # a prefix that repeatedly favors the first catalog entries.
                rng.shuffle(pairs)
                for sample_i in range(per_template):
                    ai, bi = pairs[sample_i % len(pairs)]
                    ni, actor_i = divmod(sample_i // len(pairs), len(actors))
                    a, b = sites[ai], sites[bi]
                    alias_a = catalog.maps[map_id][a][(ti + actor_i) % len(catalog.maps[map_id][a])]
                    alias_b = catalog.maps[map_id][b][(ti + ni) % len(catalog.maps[map_id][b])]
                    name, n = actors[actor_i], numbers[(ni + ti) % len(numbers)]
                    text = form.format(a=alias_a, b=alias_b, name=name, n=n)
                    answer = {
                        "rotate": call("plan.rotate", site=b, instead_of=a),
                        "move": call("commitment.move", site=b, from_site=a),
                        "incoming": call("report.incoming", site=b, count=count(int(n) if n.isdecimal() else numbers.index(n) + 2)),
                        "follow": call("request.follow", actor=name, site=b),
                        "cover": call("request.cover", site=b, actor=name),
                        "support": call("request.support", site=b, **({"role": "cleric"} if "healer" in text.lower() or "cleric" in text.lower() else {})),
                        "clear": call("report.clear", site=b),
                        "threat": call("report.threat", site=b, role="infiltrator"),
                        "noise": call("no_action"),
                    }[family]
                    context = {}
                    tags = ["teacher", "bot_coordination", family]
                    if family in ("follow", "move"):
                        context["cues"] = [{"actor": name, "kind": "heading", "site": b, "from_site": a}]
                    if family == "follow":
                        context["history"] = [message(f"hist.{serial}", name, f"Heading from {alias_a} to {alias_b} now.", 900, "bot")]
                        context["participants"] = [name]
                    if family == "cover":
                        context["participants"] = [name]
                    if family == "move":
                        context.update(speaker=name, source="bot")
                    if family in ("support", "cover"):
                        context["cues"] = [{"actor": "You", "kind": "ping", "site": b}]
                    if family == "clear" and actor_i % 2:
                        old = message(f"hist.{serial}", name, f"Enemies were near {alias_b}.", 1800)
                        context.update(history=[old], reports=[{"id": f"r{serial}", "owner": name, "revision": 1,
                            "site": b, "message_id": old["id"], "age_ms": 1800}])
                    if family == "noise" and actor_i % 2:
                        context["cues"] = [{"actor": name, "kind": "heading", "site": b, "from_site": a}]
                        tags.append("motion_only")
                    if family == "follow" and actor_i % 3 == 0:
                        other = actors[(actor_i + 1) % len(actors)]
                        context["cues"].append({"actor": other, "kind": "heading", "site": b, "from_site": a})
                        if name not in text:
                            answer = call("inconclusive")
                    key = (map_id, text.casefold(), repr(sorted(context.items())))
                    if key in seen:
                        continue
                    seen.add(key)
                    serial += 1
                    ident = f"teacher.bots.{serial}"
                    group = f"teacher.bots.{family}.{ti}"
                    yield snapshot(ident, group, map_id, text, [answer], tags, **context)

        # Contrastive scenes keep the wording fixed while changing only the
        # information available to the squad at send time.
        a, b = sites[0], sites[-1]
        place_a, place_b = catalog.maps[map_id][a][0], catalog.maps[map_id][b][0]
        for scene_i, (text, answer, cues, history, tags) in enumerate((
            ("Follow her over there.", call("request.follow", actor="Mira", site=b),
             [{"actor": "Mira", "kind": "heading", "site": b, "from_site": a}],
             [message("teacher.bots.contrast.hist1", "Mira", f"I'm heading from {place_a} to {place_b}.", 700, "bot")],
             ["minimal_pair", "follow", "single_visible_leader"]),
            ("Follow her over there.", call("inconclusive"), [],
             [message("teacher.bots.contrast.hist2", "Mira", f"I'm heading from {place_a} to {place_b}.", 700, "bot")],
             ["minimal_pair", "follow", "missing_visible_leader"]),
            ("Follow her over there.", call("inconclusive"),
             [{"actor": "Mira", "kind": "heading", "site": b, "from_site": a},
              {"actor": "Kite", "kind": "heading", "site": b, "from_site": a}], [],
             ["minimal_pair", "follow", "ambiguous_leader"]),
            ("Squad, head there now.", call("plan.rotate", site=b),
             [{"actor": "Mira", "kind": "ping", "site": b}], [],
             ["minimal_pair", "rotate", "one_objective_cue"]),
            ("Squad, head there now.", call("inconclusive"), [], [],
             ["minimal_pair", "rotate", "missing_objective_cue"]),
            ("Squad, head there now.", call("inconclusive"),
             [{"actor": "Mira", "kind": "ping", "site": a}, {"actor": "Kite", "kind": "ping", "site": b}], [],
             ["minimal_pair", "rotate", "ambiguous_objective_cue"]),
            (f"I'm heading to {place_b} from {place_a} now.", call("commitment.move", site=b, from_site=a),
             [{"actor": "Mira", "kind": "heading", "site": b, "from_site": a}], [],
             ["minimal_pair", "bot_commitment", "current_bot_line"]),
            ("Mira is moving toward the objective.", call("no_action"),
             [{"actor": "Mira", "kind": "heading", "site": b, "from_site": a}], [],
             ["minimal_pair", "motion_only", "visible_movement"]),
            ("That bot has a great cloak.", call("no_action"),
             [{"actor": "Mira", "kind": "heading", "site": b, "from_site": a}], [],
             ["minimal_pair", "motion_only", "unrelated_chatter"]),
        )):
            serial += 1
            context = {"cues": cues, "history": history} if cues or history else {}
            if "current_bot_line" in tags:
                context.update(source="bot", speaker="Mira")
            ident = f"teacher.bots.{serial}"
            yield snapshot(ident, f"teacher.bots.contrast.{scene_i}", map_id,
                           text, [answer], ["teacher", "bot_coordination", *tags], **context)

        # A compact two-clause squad exchange teaches one answer per clause.
        serial += 1
        two_clause = f"Scout report: three enemies are advancing on {place_a}. Mira, cover {place_b}."
        yield snapshot(f"teacher.bots.{serial}", "teacher.bots.two_clause.0", map_id, two_clause,
                       [call("report.incoming", site=a, count=count(3)),
                        call("request.cover", site=b, actor="Mira")],
                       ["teacher", "bot_coordination", "two_clause"], participants=["Mira"])
