"""Large, balanced two-clause field-chat shard for the offline trainer."""

from itertools import product

from seed import call, count, snapshot


PLAYERS = ("Mira", "Kite", "Fenn", "Ari", "Bee", "Sam", "Joss", "Wren")
NUMBERS = ((2, "two"), (3, "3"), (4, "four"), (5, "5"), (6, "six"), (8, "8"))

# Tuples are (intent, phrase, optional grounded role). Phrases use {p}, {q},
# {n}, {hi}, and {actor}. Every utterance is split into two short clauses.
CLAUSES = (
    ("incoming", "{n} coming into {p}", None),
    ("incoming", "{n} headed for {p}", None),
    ("incoming", "{p} inc {n} bodies", None),
    ("incoming", "red stack at {p}, count {n}", None),
    ("incoming", "{n}-{hi} pushing {p}", None),
    ("incoming", "between {n} and {hi} on the {p} side", None),
    ("threat", "rogue watching {p}", "infiltrator"),
    ("threat", "archer holding {p} angle", "archer"),
    ("threat", "catapult spotted near {p}", "catapult"),
    ("threat", "cleric tucked behind {p}", "cleric"),
    ("threat", "stealth at {p}", "infiltrator"),
    ("threat", "siege parked by {p}", "catapult"),
    ("clear", "{p} clear, swept it", None),
    ("clear", "no reds at {p} now", None),
    ("clear", "{p} is empty", None),
    ("support", "need peel at {p}", None),
    ("support", "heals at {p}, low hp", "cleric"),
    ("support", "cleric help at {p}", "cleric"),
    ("support", "send backup to {p}", None),
    ("cover", "{actor} guard {p}", None),
    ("cover", "{actor} hold the {p} approach", None),
    ("rotate", "push {p}, leave {q}", None),
    ("rotate", "take {p} instead of {q}", None),
    ("rotate", "rally {p}, skip {q}", None),
    ("move", "im moving to {p} from {q}", None),
    ("move", "on my way {p}, leaving {q}", None),
    ("move", "rotating into {p} from {q}", None),
    ("follow", "follow {actor} to {p}", None),
    ("follow", "stack on {actor} at {p}", None),
    ("follow", "trail {actor} through {p}", None),
    ("noise", "quote from last round: 'push {p} now'", None),
    ("noise", "dont push {p}, just testing chat", None),
    ("noise", "if {p} falls later we'd ask for help", None),
    ("noise", "what does {p} stand for on this map", None),
    ("noise", "is {p} the one with the bridge", None),
    ("noise", "we waited {n} sec by {p}, no call", None),
    ("noise", "the replay said '{n} at {p}', yesterday", None),
    ("noise", "dont send anyone to {p}, old vod", None),
    ("noise", "if i see {p} later i'll ping", None),
    ("noise", "did they say {n} or fps at {p}", None),
    ("ambiguous", "can someone help over there", None),
    ("ambiguous", "go to the other one maybe", None),
    ("ambiguous", "cover that spot from before", None),
    ("ambiguous", "same one as their last push", None),
    ("ambiguous", "that call was for somewhere else", None),
)


def _render(spec, site, other, place, other_place, number, word, high, high_word, actor):
    intent, phrase, role = spec
    kind = {"incoming": "report.incoming", "threat": "report.threat", "clear": "report.clear",
            "support": "request.support", "cover": "request.cover", "rotate": "plan.rotate",
            "move": "commitment.move", "follow": "request.follow", "noise": "no_action",
            "ambiguous": "inconclusive"}[intent]
    text = phrase.format(p=place, q=other_place, n=word, hi=high_word, actor=actor)
    answer = call(kind)
    context = {}
    if kind == "report.incoming":
        answer.update(site=site, count=count(number, high) if "{hi}" in phrase else count(number))
    elif kind == "report.threat":
        answer.update(site=site, **({"role": role} if role else {}))
    elif kind in ("report.clear", "request.support"):
        answer["site"] = site
        if kind == "request.support" and role:
            answer["role"] = role
    elif kind == "request.cover":
        answer.update(site=site, actor=actor)
        context["participants"] = [actor]
    elif kind == "plan.rotate":
        answer.update(site=site, instead_of=other)
    elif kind == "commitment.move":
        answer.update(site=site, from_site=other)
    elif kind == "request.follow":
        answer.update(site=site, actor=actor)
        context.update(participants=[actor], cues=[{"actor": actor, "kind": "heading",
                                                    "site": site, "from_site": other}])
    elif kind == "inconclusive":
        context["cues"] = [{"actor": "Mira", "kind": "ping", "site": site},
                           {"actor": "Kite", "kind": "ping", "site": other}]
    return text, answer, context


def rows(catalog, rng, limit=300000):
    """Yield up to limit unique snapshots; template-pair groups span both maps."""
    if type(limit) is not int or limit < 0:
        raise ValueError("limit must be a nonnegative integer")
    if limit == 0:
        return
    exclusive = {"rotate", "cover", "move", "follow", "ambiguous"}
    pairs = []
    for first_ix, second_ix in product(range(len(CLAUSES)), repeat=2):
        first_intent, second_intent = CLAUSES[first_ix][0], CLAUSES[second_ix][0]
        # Avoid mutually exclusive simultaneous instructions: one rotate plan,
        # one personal move, or one named guard cannot serve two destinations.
        if first_intent == second_intent and first_intent in exclusive:
            continue
        if {first_intent, second_intent} == {"cover", "follow"}:
            continue
        pairs.append((first_ix, second_ix))
    rng.shuffle(pairs)
    serial = 0
    seen = set()
    actors = list(PLAYERS)
    yielded = 0
    for first_ix, second_ix in pairs:
        first, second = CLAUSES[first_ix], CLAUSES[second_ix]
        group = f"teacher.field.large.pair.{first_ix:02d}.{second_ix:02d}"
        batches = []
        for map_id in ("coppermere", "rimegate"):
            sites = list(catalog.maps[map_id])
            site_pairs = [(a, b) for a in sites for b in sites if a != b]
            rng.shuffle(site_pairs)
            # A quota per template pair and map ensures lexical balance while
            # still leaving enough combinations to reach the requested shard.
            remaining_pairs = max(1, len(pairs) * 2)
            quota = max(1, (limit + remaining_pairs - 1) // remaining_pairs)
            emitted = 0
            attempts = 0
            batch = []
            while emitted < quota and attempts < quota * 20:
                attempts += 1
                site, other = site_pairs[rng.randrange(len(site_pairs))]
                aliases = catalog.maps[map_id][site]
                other_aliases = catalog.maps[map_id][other]
                place = aliases[rng.randrange(len(aliases))]
                other_place = other_aliases[rng.randrange(len(other_aliases))]
                number, word = NUMBERS[rng.randrange(len(NUMBERS))]
                high, high_word = next(((value, token) for value, token in NUMBERS if value > number),
                                       (number + 1, str(number + 1)))
                actor = actors[rng.randrange(len(actors))]
                text_a, answer_a, context_a = _render(first, site, other, place, other_place,
                                                      number, word, high, high_word, actor)
                text_b, answer_b, context_b = _render(second, other, site, other_place, place,
                                                      number, word, high, high_word, actor)
                text = text_a + ". " + text_b
                context = {}
                participants = list(dict.fromkeys(context_a.get("participants", []) + context_b.get("participants", [])))
                cues = context_a.get("cues", []) + context_b.get("cues", [])
                if participants:
                    context["participants"] = participants
                if cues:
                    context["cues"] = cues[:4]
                key = (map_id, text.casefold(), repr([answer_a, answer_b]), repr(context))
                if key in seen:
                    continue
                seen.add(key)
                serial += 1
                ident = f"teacher.field.large.{serial:07d}"
                answers = [answer_a, answer_b]
                batch.append(snapshot(ident, group, map_id, text, answers,
                                      ("teacher", "field_chat", "two_clause"), **context))
                emitted += 1
            batches.append(batch)
        # Interleave maps so even a truncated scale request retains paired
        # examples under the same scenario group on both battlegrounds.
        for left, right in zip(*batches):
            yield left
            yielded += 1
            if yielded >= limit:
                return
            yield right
            yielded += 1
            if yielded >= limit:
                return
