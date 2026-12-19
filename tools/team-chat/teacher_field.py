"""Fast PvP field-chat corpus shard authored independently of the starter phrases."""

from seed import call, count, snapshot


# Each entry is a separate utterance pattern and intent. Slots are deliberately
# terse; map aliases, counts, and scene context supply broad lexical variation.
FIELD = [
    ("incoming", "{n} bodies on {p}, moving in", "report.incoming"),
    ("incoming", "red stack headed {p} rn, {n}", "report.incoming"),
    ("incoming", "{p} inc, saw {n} cross over", "report.incoming"),
    ("incoming", "they're rotating into {p} with {n}", "report.incoming"),
    ("incoming", "{n} pushing {p} from the lane", "report.incoming"),
    ("incoming", "eyes {p}: {n} closing fast", "report.incoming"),
    ("threat", "rogue posted up at {p}", "report.threat"),
    ("threat", "stealth on {p}, dont walk solo", "report.threat"),
    ("threat", "catapult sighted near {p}", "report.threat"),
    ("threat", "archer holding {p} angle", "report.threat"),
    ("threat", "cleric tucked behind {p}", "report.threat"),
    ("threat", "think siege is parked at {p}", "report.threat"),
    ("clear", "{p} clear, swept it", "report.clear"),
    ("clear", "no red at {p} rn", "report.clear"),
    ("clear", "{p} is empty, rotate off", "report.clear"),
    ("clear", "checked {p}, all quiet", "report.clear"),
    ("support", "need peel at {p}", "request.support"),
    ("support", "help us stabilize {p} pls", "request.support"),
    ("support", "heals on {p}, low hp", "request.support"),
    ("support", "cleric swing {p} if free", "request.support"),
    ("support", "anyone can reinforce {p}?", "request.support"),
    ("cover", "{who} hold {p} entrance", "request.cover"),
    ("cover", "{who} watch the {p} approach", "request.cover"),
    ("cover", "{who} stay {p}, dont chase", "request.cover"),
    ("rotate", "take {p}, skip {q} now", "plan.rotate"),
    ("rotate", "{p} over {q}, their stack split", "plan.rotate"),
    ("rotate", "rally {p}, leave {q}", "plan.rotate"),
    ("move", "im peeling to {p} from {q}", "commitment.move"),
    ("move", "rotating to {p} from {q}, coming", "commitment.move"),
    ("move", "on {p} in 5, leaving {q}", "commitment.move"),
    ("follow", "follow {who} thru {p}", "request.follow"),
    ("follow", "stack on {who} at {p}", "request.follow"),
    ("follow", "{who} has lead, trail them {p}", "request.follow"),
    ("noise", "nice fight at {p}, gg", "no_action"),
    ("noise", "last round we lost {p} lol", "no_action"),
    ("noise", "guide says 'push {p} now' btw", "no_action"),
    ("noise", "if they hit {p} later we rotate", "no_action"),
    ("noise", "was that {n} fps near {p}?", "no_action"),
    ("noise", "{p} looks sick after the fog pass", "no_action"),
    ("ambiguous", "same play as before, send help there", "inconclusive"),
    ("ambiguous", "theyre on the other one, maybe", "inconclusive"),
    ("ambiguous", "hold that spot, cant see which", "inconclusive"),
    ("incoming", "{p} taking pressure, {n} on the path", "report.incoming"),
    ("incoming", "confirmed {n} rotating toward {p}", "report.incoming"),
    ("incoming", "{n} reds spotted en route {p}", "report.incoming"),
    ("incoming", "they broke mid, pushing {p} {n} deep", "report.incoming"),
    ("incoming", "{p} needs eyes, group of {n} inbound", "report.incoming"),
    ("incoming", "enemy wave {n} strong at {p}", "report.incoming"),
    ("incoming", "{n} just left bridge for {p}", "report.incoming"),
    ("incoming", "{p} getting a {n} man hit", "report.incoming"),
    ("incoming", "saw {n} cut toward {p}", "report.incoming"),
    ("incoming", "{n} are collapsing on {p}", "report.incoming"),
    ("incoming_range", "{n}-{hi} pushing {p}", "report.incoming"),
    ("incoming_range", "saw between {n} and {hi} headed for {p}", "report.incoming"),
    ("incoming_range", "{p} has {n} to {hi} on approach", "report.incoming"),
    ("threat", "bow holding high ground by {p}", "report.threat"),
    ("threat", "possible archer nest at {p}", "report.threat"),
    ("threat", "saw a healer hiding in {p}", "report.threat"),
    ("threat", "enemy siege setup near {p}", "report.threat"),
    ("threat", "stealther watching {p} door", "report.threat"),
    ("threat", "rogue just vanished at {p}", "report.threat"),
    ("threat", "archer has free shots over {p}", "report.threat"),
    ("threat", "cleric camping backline {p}", "report.threat"),
    ("clear", "we own {p}, no contest", "report.clear"),
    ("clear", "nothing red on {p} side", "report.clear"),
    ("clear", "{p} safe to cross for now", "report.clear"),
    ("clear", "nobody guarding {p} atm", "report.clear"),
    ("clear", "just passed {p}, no enemies", "report.clear"),
    ("clear", "{p} is uncontested right now", "report.clear"),
    ("support", "im stuck at {p}, need bodies", "request.support"),
    ("support", "send one to {p}, we're thin", "request.support"),
    ("support", "can somebody bail me out {p}", "request.support"),
    ("support", "need a cleric on {p} asap", "request.support"),
    ("support", "team help {p}, getting dogpiled", "request.support"),
    ("support", "backup requested at {p}", "request.support"),
    ("support", "peel for the {p} crew", "request.support"),
    ("support", "{p} needs another set of hands", "request.support"),
    ("cover", "{who} anchor {p} for a sec", "request.cover"),
    ("cover", "{who} dont leave {p} open", "request.cover"),
    ("cover", "{who} sit on {p} while we rotate", "request.cover"),
    ("cover", "{who} can you screen {p}?", "request.cover"),
    ("cover", "{who} guard our exit at {p}", "request.cover"),
    ("cover", "{who} keep {p} locked down", "request.cover"),
    ("rotate", "lets flip {q} and pressure {p}", "plan.rotate"),
    ("rotate", "hit {p} instead, leave {q}", "plan.rotate"),
    ("rotate", "new call: push {p}, not {q}", "plan.rotate"),
    ("rotate", "leave {q} and group {p}", "plan.rotate"),
    ("rotate", "{p} is softer, swap off {q}", "plan.rotate"),
    ("rotate", "go {p} now, {q} can wait", "plan.rotate"),
    ("rotate", "hard rotate to {p}, stop feeding {q}", "plan.rotate"),
    ("rotate", "drop the {q} push and take {p}", "plan.rotate"),
    ("move", "im headed {p}, coming off {q}", "commitment.move"),
    ("move", "my route is {q} into {p}", "commitment.move"),
    ("move", "leaving {q} now, meet at {p}", "commitment.move"),
    ("move", "im rotating over {p} from {q}", "commitment.move"),
    ("move", "taking the long way from {q} to {p}", "commitment.move"),
    ("move", "ill join {p} after disengaging {q}", "commitment.move"),
    ("follow", "play off {who} at {p}", "request.follow"),
    ("follow", "{who} is going {p}, move with them", "request.follow"),
    ("follow", "everyone collapse on {who} {p}", "request.follow"),
    ("follow", "copy {who}'s route through {p}", "request.follow"),
    ("follow", "trail {who}, destination {p}", "request.follow"),
    ("follow", "stay glued to {who} at {p}", "request.follow"),
    ("noise", "{p} was a mess last scrim", "no_action"),
    ("noise", "quote from vod: 'help {p} now'", "no_action"),
    ("noise", "not calling {p}, just testing aliases", "no_action"),
    ("noise", "could we rename {p} someday", "no_action"),
    ("noise", "if {p} falls, maybe rotate later", "no_action"),
    ("noise", "{p} was clear at the start of last round", "no_action"),
    ("noise", "anyone remember the route to {p}?", "no_action"),
    ("noise", "i typed {n} but meant fps, ignore", "no_action"),
    ("noise", "{p} screenshot needs less bloom", "no_action"),
    ("noise", "heard the call about {p} yesterday", "no_action"),
    ("ambiguous", "go to the usual one, you know", "inconclusive"),
    ("ambiguous", "cover the place i pinged earlier", "inconclusive"),
    ("ambiguous", "send a couple over there i think", "inconclusive"),
    ("ambiguous", "take the other bridge, which one tho", "inconclusive"),
    ("ambiguous", "push that objective from before", "inconclusive"),
    ("ambiguous", "same destination as their last rotate", "inconclusive"),
    # v2 additions: explicit negation, conditions, quoted text, and questions
    # balance genuine calls against lexical near-misses.
    ("noise", "dont push {p}, just checking alias spelling", "no_action"),
    ("noise", "dont send anyone {p}, this is only a vod note", "no_action"),
    ("noise", "dont rotate {p}, last round recap only", "no_action"),
    ("noise", "if they ever hit {p}, we'd ask for help", "no_action"),
    ("noise", "if {p} falls next game then maybe we rotate", "no_action"),
    ("noise", "if i saw reds at {p} i'd call it", "no_action"),
    ("noise", "quote: 'need help at {p}' was from yesterday", "no_action"),
    ("noise", "someone typed 'inc {p} {n}' in the guide", "no_action"),
    ("noise", "the old call was 'push {p} now'", "no_action"),
    ("noise", "why did we say '{n} at {p}' last match?", "no_action"),
    ("noise", "what does {p} mean on this map?", "no_action"),
    ("noise", "is {p} the one with the nice lighting?", "no_action"),
    ("noise", "anyone know if {p} is open today?", "no_action"),
    ("noise", "did the replay show {n} at {p} or fps?", "no_action"),
    ("noise", "we waited {n} sec near {p}, then queued", "no_action"),
    ("noise", "{n} minutes until scrim, meet nowhere yet", "no_action"),
    ("noise", "i need {n} more seconds to screenshot {p}", "no_action"),
    ("noise", "{p} clip was from round {n}", "no_action"),
    ("incoming", "{n} more just peeled toward {p}", "report.incoming"),
    ("incoming", "fresh eyes: {n} on {p} route", "report.incoming"),
    ("incoming", "count is {n}, theyre pressing {p}", "report.incoming"),
    ("incoming", "{p} push has {n} bodies behind it", "report.incoming"),
    ("incoming", "just saw {n} crossing into {p}", "report.incoming"),
    ("incoming", "{n} headed {p}, no flank yet", "report.incoming"),
    ("incoming_range", "roughly {n} to {hi} at {p}", "report.incoming"),
    ("incoming_range", "{p} pressure maybe {n}-{hi} enemies", "report.incoming"),
    ("incoming_range", "count looks {n}–{hi}, moving for {p}", "report.incoming"),
    ("incoming_range", "could be between {n} and {hi} coming {p}", "report.incoming"),
    ("incoming_range", "saw {n} to {hi} reds on the {p} side", "report.incoming"),
    ("incoming_range", "{n}-{hi} rotating into {p}, hard to tell", "report.incoming"),
    ("threat", "i saw a bow at {p}, careful", "report.threat"),
    ("threat", "someone stealth is sitting {p}", "report.threat"),
    ("threat", "enemy cleric just tucked into {p}", "report.threat"),
    ("threat", "siege silhouette by {p}, might be catapult", "report.threat"),
    ("threat", "archer freecasting around {p}", "report.threat"),
    ("threat", "possible rogue in the {p} brush", "report.threat"),
    ("clear", "{p} has zero contest at the moment", "report.clear"),
    ("clear", "walked the {p} lane, clear", "report.clear"),
    ("clear", "our side of {p} is empty", "report.clear"),
    ("clear", "no one showed at {p} after all", "report.clear"),
    ("support", "need a body at {p}, getting focused", "request.support"),
    ("support", "can i get a peel on {p}?", "request.support"),
    ("support", "we're outnumbered at {p}, send help", "request.support"),
    ("support", "cleric pls rotate to {p}, hp critical", "request.support"),
    ("support", "reinforce our {p} group if able", "request.support"),
    ("cover", "{who}, watch the back door at {p}", "request.cover"),
    ("cover", "{who} stay on {p}, i'll rotate", "request.cover"),
    ("cover", "{who} anchor {p} while we reset", "request.cover"),
    ("cover", "{who}, guard {p} from a flank", "request.cover"),
    ("rotate", "our next hit is {p}, leave {q} alone", "plan.rotate"),
    ("rotate", "switch focus to {p}, not {q}", "plan.rotate"),
    ("rotate", "reset off {q} and pressure {p}", "plan.rotate"),
    ("rotate", "{p} is free, stop forcing {q}", "plan.rotate"),
    ("rotate", "call changed: {p} instead of {q}", "plan.rotate"),
    ("move", "moving to {p} via {q}", "commitment.move"),
    ("move", "im crossing from {q}, destination {p}", "commitment.move"),
    ("move", "on the way {p}, leaving {q} behind", "commitment.move"),
    ("move", "i can reach {p} from {q} in a bit", "commitment.move"),
    ("follow", "follow {who}, they're rotating {p}", "request.follow"),
    ("follow", "{who} is our anchor, stack {p}", "request.follow"),
    ("follow", "take {who}'s path toward {p}", "request.follow"),
    ("follow", "play near {who} over at {p}", "request.follow"),
    ("split.incoming_support", "{n} on {p}. cleric help {q}", "multi"),
    ("split.incoming_support", "{n}-{hi} hit {p}. need peel at {q}", "multi"),
    ("split.incoming_support", "incoming {n} at {p}. send a cleric {q}", "multi"),
    ("split.incoming_support", "{p} has {n} reds. help our line {q}", "multi"),
    ("split.threat_cover", "rogue at {p}. {who} guard {q}", "multi"),
    ("split.incoming_rotate", "{n} to {p}. rotate {q} instead", "multi"),
    ("split.incoming_clear", "{n} approaching {p}. {q} is clear", "multi"),
]

NUMBERS = ((2, "two"), (3, "3"), (4, "four"), (5, "5"), (6, "six"), (8, "8"))
PLAYERS = ("Mira", "Kite", "Fenn", "Ari", "Bee", "Sam", "Joss", "Wren")
ROLES = (("rogue", "infiltrator"), ("siege", "catapult"), ("archer", "archer"),
         ("cleric", "cleric"))


def rows(catalog, rng, per_template=32):
    if type(per_template) is not int or per_template < 1:
        raise ValueError("per_template must be a positive integer")
    serial = 0
    seen = set()
    # A bounded but varied pool keeps scale runs useful without making the
    # common default disproportionately large.
    sample_size = min(per_template, 158)
    for template_ix, (family, pattern, kind) in enumerate(FIELD):
        for map_id in ("coppermere", "rimegate"):
            sites = list(catalog.maps[map_id])
            # All templates receive the same bounded sample on both maps.
            combos = [(ix, ai, ni) for ix, site in enumerate(sites)
                      for ai in range(len(catalog.maps[map_id][site])) for ni in range(len(NUMBERS))]
            for ix, alias_ix, ni in rng.sample(combos, min(sample_size, len(combos))):
                site = sites[ix]
                place = catalog.maps[map_id][site][alias_ix]
                number, word = NUMBERS[ni]
                other = sites[(ix + 1 + (ni % (len(sites) - 1))) % len(sites)]
                other_alias = catalog.maps[map_id][other][(alias_ix + ni) % len(catalog.maps[map_id][other])]
                actor = PLAYERS[(ix + alias_ix + ni) % len(PLAYERS)]
                hi_number, hi_word = NUMBERS[(ni + 2) % len(NUMBERS)]
                if hi_number < number:
                    hi_number, hi_word = number + 1, str(number + 1)
                text = pattern.format(p=place, q=other_alias, who=actor, n=word, hi=hi_word)
                answer = call(kind)
                context = {}
                if kind == "report.incoming":
                    answer.update(site=site, count=count(number, hi_number) if family == "incoming_range" else count(number))
                elif kind == "report.threat":
                    answer["site"] = site
                    found = next(((alias, rid) for alias, rid in ROLES if alias in text.lower()), None)
                    if found:
                        answer["role"] = found[1]
                elif kind in ("report.clear", "request.support"):
                    answer["site"] = site
                    if kind == "request.support" and ("heals" in text.lower() or "cleric" in text.lower()):
                        answer["role"] = "cleric"
                elif kind == "request.cover":
                    answer.update(site=site, actor=actor)
                    context["participants"] = [actor]
                elif kind == "plan.rotate":
                    answer.update(site=site, instead_of=other)
                elif kind == "commitment.move":
                    answer.update(site=site, from_site=other)
                elif kind == "request.follow":
                    answer.update(actor=actor, site=site)
                    context.update(participants=[actor], cues=[{"actor": actor, "kind": "heading",
                                                                "site": site, "from_site": other}])
                elif kind == "inconclusive":
                    context["cues"] = [{"actor": actor, "kind": "ping", "site": site},
                                       {"actor": "Wren", "kind": "ping", "site": other}]
                elif kind == "multi":
                    first = call("report.incoming", site=site,
                                 count=count(number, hi_number) if family == "split.incoming_support" and "-" in text
                                 else count(number))
                    if family == "split.incoming_support":
                        second = call("request.support", site=other,
                                      **({"role": "cleric"} if "cleric" in text.lower() else {}))
                    elif family == "split.threat_cover":
                        first = call("report.threat", site=site, role="infiltrator")
                        second = call("request.cover", site=other, actor=actor)
                        context["participants"] = [actor]
                    elif family == "split.incoming_rotate":
                        second = call("plan.rotate", site=other)
                    else:
                        second = call("report.clear", site=other)
                    answer = [first, second]
                serial += 1
                ident = f"teacher.field.{serial:06d}"
                group = f"teacher.field.template.{template_ix:03d}"
                key = (map_id, text.casefold(), repr(answer), repr(context))
                if key in seen:
                    continue
                seen.add(key)
                if serial % 13 == 0:
                    text = text.replace("moving", "movin").replace("coming", "comin")
                answers = answer if isinstance(answer, list) else [answer]
                yield snapshot(ident, group, map_id, text, answers, ("teacher", "field_chat", family), **context)
