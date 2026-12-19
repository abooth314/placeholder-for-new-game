"""Large, state-diverse report-thread corpus for the offline chat trainer."""

from itertools import product

from seed import call, count, message, patch, report, snapshot


PLAYERS = ("Mira", "Kite", "Sam", "Ari", "Bee", "Fenn", "Joss", "Rook")
MAPS = ("coppermere", "rimegate")
PATCH_WORDING = (
    "for my {site} call, count {n} instead", "update my {site} report to {n}",
    "make the count on my {site} warning {n}", "my {site} number should be {n}",
)
RETRACT_WORDING = (
    "withdraw my warning at {site}, keep the {other} one",
    "take back my call from {site}, leave {other} alone",
    "cancel my {site} report but keep the one at {other}",
    "scratch my warning at {site}, the {other} call still stands",
)
AMBIGUOUS_WORDING = ("scratch that", "withdraw that warning", "retract my call", "take that one back")
LATEST_WORDING = ("take back my latest report", "withdraw the newer call", "cancel the most recent warning")


def rows(catalog, rng, limit=300000):
    """Yield up to limit unique meaningful snapshots, never using Timberline."""
    if type(limit) is not int or not 1 <= limit <= 1_000_000:
        raise ValueError("limit must be an integer from 1 to 1,000,000")
    emitted = 0
    ordinal = 0
    seen = set()
    map_emitted = {map_id: 0 for map_id in MAPS}

    def emit(map_id, family, text, answer, speaker, history, reports):
        nonlocal ordinal, emitted
        semantic = (map_id, text.casefold(),
                    tuple((m["speaker"], m["text"].casefold()) for m in history),
                    tuple((r["owner"], r["site"], repr(r.get("count"))) for r in reports),
                    repr(answer), speaker)
        if (semantic in seen or emitted >= limit or
                map_emitted[map_id] >= map_targets[map_id]):
            return None
        seen.add(semantic)
        ordinal += 1
        emitted += 1
        map_emitted[map_id] += 1
        rid = f"teacher.threads.large.{map_id}.{ordinal}"
        return snapshot(rid, f"teacher.threads.large.{family}", map_id, text, [answer],
                        ["teacher", "report_thread", "large", family], speaker=speaker,
                        history=history, reports=reports)

    map_targets = {MAPS[0]: (limit + 1) // 2, MAPS[1]: limit // 2}
    for map_id in MAPS:
        sites = list(catalog.maps[map_id])
        # Cross product is intentionally over meaning-bearing state: two own
        # destinations, owners, independent count ranges and a third-party
        # observation at the same place. It scales without ID/timestamp noise.
        for target_i, target in enumerate(sites):
            if map_emitted[map_id] >= map_targets[map_id]: break
            for other_i, other in enumerate(sites):
                if map_emitted[map_id] >= map_targets[map_id]: break
                if target == other:
                    continue
                target_name = catalog.maps[map_id][target][(target_i + other_i) % len(catalog.maps[map_id][target])]
                other_name = catalog.maps[map_id][other][(other_i + target_i + 1) % len(catalog.maps[map_id][other])]
                for owner_i, owner in enumerate(PLAYERS):
                    if map_emitted[map_id] >= map_targets[map_id]: break
                    teammate = next(PLAYERS[(owner_i + offset + other_i) % len(PLAYERS)]
                                    for offset in range(1, len(PLAYERS))
                                    if PLAYERS[(owner_i + offset + other_i) % len(PLAYERS)] != owner)
                    external = next(PLAYERS[(owner_i + offset + target_i) % len(PLAYERS)]
                                    for offset in range(1, len(PLAYERS))
                                    if PLAYERS[(owner_i + offset + target_i) % len(PLAYERS)] not in (owner, teammate))
                    for low, high, second_low, second_high in product(range(1, 11), range(1, 4), range(1, 8), range(1, 4)):
                        if map_emitted[map_id] >= map_targets[map_id]: break
                        # Count intervals differ in both reports and older text.
                        high1 = low + high
                        high2 = second_low + second_high
                        first_text = f"{low}-{high1} moving toward {target_name}"
                        second_text = f"{second_low}-{high2} at {other_name}"
                        # Ages and ordering express two reports separated by a
                        # teammate's ordinary coordination message.
                        base = ordinal + 1
                        own1 = message(f"large.m1.{base}", owner, first_text, 6000)
                        aside = message(f"large.m2.{base}", teammate,
                                        f"I'm holding {other_name}; do you want a rotate?", 4000)
                        own2 = message(f"large.m3.{base}", owner, second_text, 2000)
                        external_msg = message(f"large.m4.{base}", external,
                                               f"I saw {low + 1} near {target_name}", 1000)
                        id1 = f"r{(owner_i + target_i) % 8 + 1}"
                        id2 = next(f"r{i}" for i in range(1, 9) if f"r{i}" != id1)
                        id3 = next(f"r{i}" for i in range(1, 9)
                                   if f"r{i}" not in (id1, id2))
                        rep1 = report(id1, owner, target, low, own1["id"], 6000)
                        rep1["count"] = count(low, high1)
                        rep2 = report(id2, owner, other, second_low, own2["id"], 2000)
                        rep2["count"] = count(second_low, high2)
                        rep3 = report(id3, external, target, low + 1, external_msg["id"], 1000)
                        active = [rep1, rep2, rep3]
                        history = [own1, aside, own2, external_msg]

                        revised = 1 + ((low + second_low + owner_i) % 20)
                        row = emit(map_id, "patch_count_named",
                                   rng.choice(PATCH_WORDING).format(site=target_name, n=revised),
                                   patch(id1, n=revised), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "retract_named_site",
                                   rng.choice(RETRACT_WORDING).format(site=other_name, other=target_name),
                                   call("report.retract", report=id2), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "retract_ambiguous_own",
                                   rng.choice(AMBIGUOUS_WORDING), call("inconclusive"),
                                   owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "retract_latest",
                                   rng.choice(LATEST_WORDING),
                                   call("report.retract", report=id2), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "external_only_reference",
                                   f"take back my warning at {target_name}", call("inconclusive"),
                                   teammate, [own1, aside, external_msg], [rep1, rep3])
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "quoted_active_report",
                                   f'{external} wrote "{low + 1} at {target_name}" in the earlier chat',
                                   call("no_action"), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "conditional_active_report",
                                   f"if {target_name} gets {low} or more later, then we can rotate",
                                   call("no_action"), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        row = emit(map_id, "scoped_negation",
                                   f"not the {target_name} call, I meant the one at {other_name}",
                                   call("inconclusive"), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        # A report mentioned only in old context has expired;
                        # nearby active calls do not license its retraction.
                        old = message(f"large.old.{base}", owner,
                                      f"{low} coming into {target_name}", 180000)
                        chatter = message(f"large.chat.{base}", teammate,
                                          f"the route to {other_name} looked smooth", 179000)
                        recent = [own2, external_msg]
                        row = emit(map_id, "expired_reference",
                                   f"withdraw my old warning at {target_name}", call("inconclusive"),
                                   owner, [old, chatter, *recent], [rep2, rep3])
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break

                        same_surface = f"withdraw my warning at {target_name}"
                        row = emit(map_id, "same_surface_own_reference", same_surface,
                                   call("report.retract", report=id1), owner, history, active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break
                        row = emit(map_id, "same_surface_external_reference", same_surface,
                                   call("report.retract", report=id3), external,
                                   [own1, aside, own2, external_msg], active)
                        if row: yield row
                        if map_emitted[map_id] >= map_targets[map_id]: break
