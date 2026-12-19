"""Versioned chat snapshots and grounded interpretations for the offline trainer."""

from collections import Counter
from functools import lru_cache
import hashlib
from itertools import islice, product
import json
from pathlib import Path
import random
import re
import unicodedata


VERSION = 1
MAX_HISTORY = 6
MAX_REPORTS = 6
MAX_CUES = 4
MAX_CLAUSES = 4
MAX_CANDIDATES = 160
FALLBACKS = ("no_action", "inconclusive")
FIELD_TYPES = {"site", "other_site", "role", "count", "actor", "report", "patch"}
ID = re.compile(r"[a-zA-Z0-9_.:-]{1,64}\Z")
CLAUSE_BREAK = re.compile(r"(?<=[.!?;])\s+")
NUMBER_WORDS = dict(zip("one two three four five six seven eight nine ten".split(), range(1, 11)))
NUMBER = r"\d{1,3}|one|two|three|four|five|six|seven|eight|nine|ten"
COUNT = re.compile(rf"\b(?:between\s+({NUMBER})\s+and\s+({NUMBER})|"
                   rf"({NUMBER})(?:\s*(?:[-–—]|\bto\b)\s*({NUMBER}))?)\b", re.I)
UNCERTAIN_COUNT = re.compile(r"\b(?:no idea how many|unknown count|unsure how many|don['’]?t know how many)\b", re.I)
CLEAR_COUNT = re.compile(r"\b(?:forget|remove|drop|clear|scratch)\s+(?:the\s+)?count\b", re.I)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def integer(value, minimum=0, maximum=2**53 - 1):
    return type(value) is int and minimum <= value <= maximum


def identifier(value):
    return isinstance(value, str) and ID.fullmatch(value) is not None


def short_text(value, limit=160):
    return (isinstance(value, str) and value.strip() and value.isprintable()
            and len(value.encode("utf-8")) <= limit)


def canonical(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=False, separators=(",", ":"))


def normalized_text(text):
    folded = unicodedata.normalize("NFKC", text).casefold().replace("’", "'").replace("'", "")
    return " ".join(re.findall(r"\w+", folded))


def snapshot_fingerprint(row):
    """Omit arbitrary record IDs while preserving cues and roles in the conversation."""
    current = row["message"]
    speaker = current["speaker"]
    return hashlib.sha256(canonical({
        "map": row["map"],
        "current": (speaker, current.get("source", "player"), normalized_text(current["text"])),
        "history": [(item["speaker"], item.get("source", "player"), normalized_text(item["text"]))
                    for item in row.get("history", [])],
        "reports": sorted((item["owner"], item["site"], canonical(item.get("count")))
                          for item in row.get("reports", [])),
        "cues": sorted((item["actor"], item["kind"], item["site"], item.get("from_site", ""))
                       for item in row.get("cues", [])),
    }).encode("utf-8")).digest()


def sha256(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


@lru_cache(maxsize=512)
def alias_match(alias):
    return re.compile(r"(?<!\w)" + re.escape(alias) + r"(?!\w)", re.I)


class Catalog:
    def __init__(self, path):
        self.path = Path(path)
        self.data = json.loads(self.path.read_text(encoding="utf-8"))
        self.kinds = self.data["kinds"]
        self.maps = self.data["maps"]
        self.roles = self.data["roles"]
        self.revision = self.data["revision"]
        require(self.data["schema_version"] == VERSION, "unsupported catalog version")
        require(identifier(self.revision), "catalog revision must be a stable ID")
        require(len(self.kinds) <= 48, "too many interpretation kinds in this catalog")
        for kind, spec in self.kinds.items():
            require(identifier(kind) and short_text(spec["description"], 400), f"invalid description for {kind}")
            require(len(spec["fields"]) <= 6 and
                    all(identifier(field) and field_type.removesuffix("?") in FIELD_TYPES
                        for field, field_type in spec["fields"].items()), f"invalid fields for {kind}")
            if "patch" in spec["fields"].values():
                require("report" in spec["fields"].values(), f"{kind} needs a report target")
        require(all(kind in self.kinds and not self.kinds[kind]["fields"] for kind in FALLBACKS),
                "both fallback kinds must be present with empty fields")
        for name, sites in self.maps.items():
            require(identifier(name) and 0 < len(sites) <= 128, f"invalid map catalog {name}")
        self.site_patterns = {name: self.patterns(sites) for name, sites in self.maps.items()}
        self.role_patterns = self.patterns(self.roles)

    @staticmethod
    def patterns(aliases):
        patterns = []
        for key, names in aliases.items():
            require(identifier(key) and isinstance(names, list) and 0 < len(names) <= 16 and
                    all(short_text(name, 80) for name in names), f"invalid aliases for {key}")
            patterns.extend((key, alias_match(name)) for name in dict.fromkeys(names))
        return patterns

    def site_name(self, map_id, site_id):
        aliases = self.maps[map_id][site_id]
        return " / ".join(aliases[:4])


def clauses(text):
    start = 0
    for separator in list(CLAUSE_BREAK.finditer(text))[:MAX_CLAUSES - 1]:
        yield start, separator.start()
        start = separator.end()
    yield start, len(text)


def utf8_range(text, start, end):
    return [len(text[:start].encode("utf-8")), len(text[:end].encode("utf-8"))]


def count_value(value):
    return (isinstance(value, dict) and set(value) == {"min", "max"} and
            integer(value["min"], 1, 999) and integer(value["max"], value["min"], 999))


def validate_message(message):
    require(isinstance(message, dict) and identifier(message.get("id")) and
            short_text(message.get("speaker"), 48) and short_text(message.get("text")),
            "message needs id, speaker, and printable UTF-8 text of at most 160 bytes")
    if "age_ms" in message:
        require(integer(message["age_ms"]), "age_ms must be a nonnegative integer")
    if "source" in message:
        require(message["source"] in ("player", "bot"), "message source must be player or bot")


def people(row):
    return list(dict.fromkeys([row["message"]["speaker"]] + row.get("participants", []) +
                              [message["speaker"] for message in row.get("history", [])] +
                              [cue["actor"] for cue in row.get("cues", [])]))


def validate_row(row, catalog, labeled):
    require(isinstance(row, dict) and integer(row.get("schema_version"), VERSION, VERSION), "unsupported snapshot version")
    require(identifier(row.get("id")) and identifier(row.get("group")), "id and group are required")
    require(row.get("map") in catalog.maps, "unknown battleground")
    sites = catalog.maps[row["map"]]
    validate_message(row.get("message"))
    for field, limit in (("history", MAX_HISTORY), ("reports", MAX_REPORTS), ("cues", MAX_CUES),
                         ("participants", 16), ("tags", 16)):
        values = row.get(field, [])
        require(isinstance(values, list) and len(values) <= limit, f"{field} has a maximum of {limit} entries")
    require(all(short_text(name, 48) for name in row.get("participants", [])), "invalid participant")
    require(all(identifier(tag) for tag in row.get("tags", [])), "invalid tag")
    message_ids = {row["message"]["id"]}
    for message in row.get("history", []):
        validate_message(message)
        require(message["id"] not in message_ids, "duplicate message ID")
        message_ids.add(message["id"])
    reports = set()
    for report in row.get("reports", []):
        require(isinstance(report, dict) and identifier(report.get("id")) and report["id"] not in reports and
                integer(report.get("revision"), 1) and short_text(report.get("owner"), 48) and
                report.get("site") in sites, "invalid active report")
        if "message_id" in report:
            require(identifier(report["message_id"]), "invalid report message ID")
        if "age_ms" in report:
            require(integer(report["age_ms"]), "invalid report age")
        if "count" in report:
            require(count_value(report["count"]) or report["count"] == "unknown", "invalid report count")
        reports.add(report["id"])
    for cue in row.get("cues", []):
        require(isinstance(cue, dict) and short_text(cue.get("actor"), 48) and
                cue.get("kind") in ("heading", "ping", "sighting") and cue.get("site") in sites and
                ("from_site" not in cue or cue["from_site"] in sites), "invalid visible cue")
    if labeled or "answers" in row:
        answers = row.get("answers")
        require(isinstance(answers, list) and len(answers) == sum(1 for _ in clauses(row["message"]["text"])),
                "answers must give one interpretation per clause (use null for an unlabeled clause)")
        for answer in answers:
            if answer is not None:
                validate_proposal(answer, row, catalog)
    if "teacher" in row:
        require("answers" in row and isinstance(row["teacher"], list) and len(row["teacher"]) <= MAX_CANDIDATES,
                "teacher scores require labeled clauses")
        seen = set()
        for score in row["teacher"]:
            require(isinstance(score, dict) and integer(score.get("clause"), 0, len(row["answers"]) - 1) and
                    type(score.get("probability")) in (float, int) and 0 <= score["probability"] <= 1,
                    "teacher probability must be in [0, 1]")
            validate_proposal(score.get("proposal"), row, catalog)
            key = (score["clause"], canonical(score["proposal"]))
            require(key not in seen, "duplicate teacher score")
            seen.add(key)


def validate_proposal(proposal, row, catalog):
    require(isinstance(proposal, dict) and proposal.get("kind") in catalog.kinds, "unknown interpretation kind")
    fields = catalog.kinds[proposal["kind"]]["fields"]
    require(set(proposal) <= {"kind", *fields}, f"unexpected fields for {proposal['kind']}")
    sites = catalog.maps[row["map"]]
    for name, field_type in fields.items():
        if field_type.endswith("?") and name not in proposal:
            continue
        value = proposal.get(name)
        field_type = field_type.removesuffix("?")
        if field_type == "patch":
            require(isinstance(value, list) and 0 < len(value) <= 2, "patch needs one or two operations")
            patched = set()
            for change in value:
                require(isinstance(change, dict) and change.get("field") in {"site", "count"} and
                        change["field"] not in patched, "invalid or repeated patch field")
                field, op = change["field"], change.get("op")
                if op == "set":
                    target = change.get("value")
                    valid = (target in sites if field == "site" else count_value(target))
                    require(set(change) == {"field", "op", "value"} and valid, "invalid patch value")
                else:
                    require(set(change) == {"field", "op"} and field == "count" and op in {"clear", "set_unknown"},
                            "invalid patch operation")
                patched.add(field)
            require([change["field"] for change in value] == sorted(patched), "sort patch fields by name")
        else:
            if field_type in {"site", "other_site"}:
                valid = isinstance(value, str) and value in sites
            elif field_type == "role":
                valid = isinstance(value, str) and value in catalog.roles
            elif field_type == "actor":
                valid = value in people(row)
            elif field_type == "report":
                valid = isinstance(value, str) and any(report["id"] == value and
                    report["owner"] == row["message"]["speaker"] for report in row.get("reports", []))
            else:
                valid = count_value(value)
            require(valid, f"invalid {name} for {proposal['kind']}")


def mentions(text, patterns):
    matches = sorted((match.start(), match.end(), key) for key, pattern in patterns for match in pattern.finditer(text))
    result = {}
    for start, end, key in matches:
        if any(a <= start and b >= end and (a, b) != (start, end) for a, b, _ in matches):
            continue
        result.setdefault(key, (start, end))
    return result


def counts(text):
    found = {}
    for match in COUNT.finditer(text):
        between_low, between_high, plain_low, plain_high = match.groups()
        left, right = (between_low, between_high) if between_low else (plain_low, plain_high)
        low = NUMBER_WORDS.get(left.lower(), int(left) if left.isdecimal() else 0)
        high = NUMBER_WORDS.get(right.lower(), int(right) if right.isdecimal() else 0) if right else low
        if 1 <= low <= high <= 999:
            found[(low, high)] = match.span()
    return found


def changes_for(text, sites, numbers):
    site_changes = [{"field": "site", "op": "set", "value": site} for site in sites]
    count_changes = [{"field": "count", "op": "set", "value": number} for number in numbers]
    if UNCERTAIN_COUNT.search(text):
        count_changes.append({"field": "count", "op": "set_unknown"})
    if CLEAR_COUNT.search(text):
        count_changes.append({"field": "count", "op": "clear"})
    return [[item] for item in site_changes + count_changes] + [
        [count, site] for count, site in product(count_changes, site_changes)
    ]


def build_candidates(row, catalog, start, end):
    """Use text, previous messages, and visible cues to supply typed values."""
    current = row["message"]
    focus = current["text"][start:end]
    patterns = catalog.site_patterns[row["map"]]
    direct_sites = mentions(focus, patterns)
    sites = list(direct_sites)
    sites.extend(site for site in mentions(current["text"], patterns) if site not in sites)
    for cue in row.get("cues", []):
        sites.extend(site for site in (cue["site"], cue.get("from_site")) if site and site not in sites)
    for earlier in reversed(row.get("history", [])):
        sites.extend(site for site in mentions(earlier["text"], patterns) if site not in sites)
    sites = sites[:6]
    primary_sites = list(direct_sites)[:6] if direct_sites else sites[:4]
    roles = list(mentions(focus, catalog.role_patterns))[:3]
    numbers = [{"min": low, "max": high} for low, high in list(counts(focus))[:3]]
    participants = [name for name in people(row) if alias_match(name).search(focus)]
    if re.search(r"\b(?:me|my lead)\b", focus, re.I):
        participants.append(current["speaker"])
    if re.search(r"\b(?:him|her|them|that (?:bot|guard|healer))\b", focus, re.I):
        participants.extend(cue["actor"] for cue in row.get("cues", []))
    participants = list(dict.fromkeys(participants))[:4]
    reports = [report["id"] for report in row.get("reports", []) if report["owner"] == current["speaker"]]
    pools = {"site": primary_sites, "other_site": sites[:4], "role": roles, "count": numbers,
             "actor": participants, "report": reports, "patch": changes_for(focus, list(direct_sites)[:4], numbers)}
    groups = []
    for kind, spec in catalog.kinds.items():
        fields = spec["fields"]
        options = []
        for field_type in fields.values():
            available = pools[field_type.removesuffix("?")]
            options.append([None, *available] if field_type.endswith("?") else available)
        group = []
        for values in islice(product(*options), MAX_CANDIDATES + 1):
            proposal = {"kind": kind}
            proposal.update((field, value) for field, value in zip(fields, values) if value is not None)
            site = proposal.get("site")
            if site and any(proposal.get(field) == site for field, kind_type in fields.items()
                            if kind_type.removesuffix("?") == "other_site"):
                continue
            group.append(proposal)
        groups.append(group)
    # Round-robin across kinds keeps a large set of possible patches from crowding out simpler calls.
    proposals = []
    for index in range(max(map(len, groups), default=0)):
        proposals.extend(group[index] for group in groups if len(group) > index)
        if len(proposals) >= MAX_CANDIDATES:
            break
    return proposals[:MAX_CANDIDATES], sum(map(len, groups)) > MAX_CANDIDATES


def describe(row, proposal, catalog):
    spec = catalog.kinds[proposal["kind"]]
    values = []
    for field, value in proposal.items():
        if field == "kind":
            continue
        field_type = spec["fields"][field].removesuffix("?")
        if field_type in ("site", "other_site"):
            value = catalog.site_name(row["map"], value)
        elif field_type == "report":
            report = next(report for report in row.get("reports", []) if report["id"] == value)
            value = report_text(row, report, catalog)
        elif field_type == "role":
            value = " / ".join(catalog.roles[value])
        elif field_type == "count":
            value = f"{value['min']} to {value['max']}" if value["min"] != value["max"] else str(value["min"])
        elif field_type == "patch":
            value = ", ".join(
                f"{change['field']} {change['op']} " +
                (catalog.site_name(row["map"], change["value"]) if change["field"] == "site"
                 else canonical(change.get("value", ""))) for change in value
            )
        values.append(f"{field.replace('_', ' ')} = {value}")
    return " ".join([spec["description"], *values])


def report_text(row, report, catalog):
    owner = "current speaker" if report["owner"] == row["message"]["speaker"] else report["owner"]
    age = f", {report['age_ms'] / 1000:g}s ago" if "age_ms" in report else ""
    return (f"report by {owner} at {catalog.site_name(row['map'], report['site'])}"
            f", count {canonical(report.get('count', 'unspecified'))}{age}")


def context_text(row, catalog, start, end):
    current = row["message"]
    source = current.get("source", "player")
    lines = [f"Current speaker {current['speaker']} ({source}): {current['text']}"]
    if (start, end) != (0, len(current["text"])):
        lines.append(f"Interpret this clause: {current['text'][start:end]}")
    reports = sorted(row.get("reports", []), key=lambda report: (
        report["owner"] != current["speaker"], report.get("age_ms", 0)))
    lines.extend("Active report: " + report_text(row, report, catalog) for report in reports)
    for cue in row.get("cues", []):
        origin = f" from {catalog.site_name(row['map'], cue['from_site'])}" if "from_site" in cue else ""
        lines.append(f"Visible cue: {cue['actor']} {cue['kind']}{origin} at {catalog.site_name(row['map'], cue['site'])}.")
    for message in reversed(row.get("history", [])):
        name = "current speaker" if message["speaker"] == current["speaker"] else message["speaker"]
        age = f" ({message['age_ms'] / 1000:g}s ago)" if "age_ms" in message else ""
        lines.append(f"{name}{age} said: {message['text']}")
    return "\n".join(lines)


def proposal_output(row, proposal, catalog, start, end):
    output = {**proposal}
    evidence = {}
    text = row["message"]["text"]
    focus = text[start:end]

    def cite(field, span):
        begin, finish = (start + offset for offset in span)
        evidence[field] = {"message_id": row["message"]["id"], "utf8_byte_range": utf8_range(text, begin, finish)}

    cite("clause", (0, len(focus)))
    site_spans = mentions(focus, catalog.site_patterns[row["map"]])
    role_spans = mentions(focus, catalog.role_patterns)
    number_spans = counts(focus)
    for field, field_type in catalog.kinds[proposal["kind"]]["fields"].items():
        if field not in proposal:
            continue
        value = proposal[field]
        field_type = field_type.removesuffix("?")
        if field_type in ("site", "other_site") and value in site_spans:
            cite(field, site_spans[value])
        elif field_type in ("site", "other_site"):
            for index, cue in enumerate(row.get("cues", [])):
                if value in (cue["site"], cue.get("from_site")):
                    evidence[field] = {"cue_index": index}
                    break
            if field not in evidence:
                for earlier in reversed(row.get("history", [])):
                    prior_span = mentions(earlier["text"], catalog.site_patterns[row["map"]]).get(value)
                    if prior_span:
                        evidence[field] = {"message_id": earlier["id"],
                                           "utf8_byte_range": utf8_range(earlier["text"], *prior_span)}
                        break
        elif field_type == "role" and value in role_spans:
            cite(field, role_spans[value])
        elif field_type == "count" and (value["min"], value["max"]) in number_spans:
            cite(field, number_spans[(value["min"], value["max"])])
        elif field_type == "actor":
            match = alias_match(value).search(focus)
            if match:
                cite(field, match.span())
            else:
                for index, cue in enumerate(row.get("cues", [])):
                    if cue["actor"] == value:
                        evidence[field] = {"cue_index": index}
                        break
        elif field_type == "report":
            report = next(item for item in row["reports"] if item["id"] == value)
            output[field] = {"report_id": value, "expected_revision": report["revision"]}
            if "message_id" in report:
                evidence[field] = {"message_id": report["message_id"]}
        elif field_type == "patch":
            for change in value:
                if change["field"] == "site" and change["value"] in site_spans:
                    cite("changes.site", site_spans[change["value"]])
                if change["field"] == "count" and change["op"] == "set":
                    number = change["value"]
                    if (number["min"], number["max"]) in number_spans:
                        cite("changes.count", number_spans[(number["min"], number["max"])])
    output["evidence"] = evidence
    return output


def shard_paths(inputs):
    paths = set()
    for entry in inputs:
        path = Path(entry)
        if path.is_dir():
            files = list(path.rglob("*.jsonl"))
            require(files, f"no JSONL shards in {path}")
        else:
            require(path.is_file(), f"dataset shard does not exist: {path}")
            files = [path]
        paths.update(file.resolve() for file in files)
    require(paths, "no dataset shards")
    return sorted(paths)


def read_rows(paths, catalog, labeled=True, included=None, excluded=None):
    for path in paths:
        with path.open(encoding="utf-8-sig") as stream:
            for line_number, line in enumerate(stream, 1):
                if not line.strip():
                    continue
                try:
                    row = json.loads(line)
                    validate_row(row, catalog, labeled)
                    if (included and row["map"] not in included) or (excluded and row["map"] in excluded):
                        continue
                except (ValueError, KeyError, TypeError, AttributeError) as error:
                    raise ValueError(f"{path}:{line_number}: {error}") from error
                yield row


def shuffled_rows(rows, size, rng):
    buffer = []
    for row in rows:
        if len(buffer) < size:
            buffer.append(row)
            continue
        slot = rng.randrange(len(buffer))
        yield buffer[slot]
        buffer[slot] = row
    rng.shuffle(buffer)
    yield from buffer


def training_rows(paths, catalog, excluded, rng):
    """Interleave shards so successive batches mix sources across a large corpus."""
    paths = list(paths)
    rng.shuffle(paths)
    lanes = [read_rows(paths[index::32], catalog, excluded=excluded)
             for index in range(min(32, len(paths)))]
    try:
        active = lanes.copy()
        while active:
            rng.shuffle(active)
            for lane in active.copy():
                block = list(islice(lane, 32))
                if len(block) < 32:
                    active.remove(lane)
                yield from block
    finally:
        for lane in lanes:
            lane.close()


def inspect_rows(rows, catalog, progress=None):
    ids, groups, signatures = set(), set(), set()
    maps, kinds, tags, misses = Counter(), Counter(), Counter(), []
    miss_count = 0
    for row in rows:
        require(row["id"] not in ids, f"duplicate snapshot ID {row['id']}")
        ids.add(row["id"])
        groups.add(row["group"])
        signatures.add(snapshot_fingerprint(row))
        maps[row["map"]] += 1
        tags.update(row.get("tags", []))
        teacher = row.get("teacher", [])
        for index, ((start, end), answer) in enumerate(zip(clauses(row["message"]["text"]), row["answers"])):
            if answer is not None:
                kinds[answer["kind"]] += 1
            if not teacher and (answer is None or answer["kind"] in FALLBACKS):
                continue
            candidates, _ = build_candidates(row, catalog, start, end)
            missing = [item["proposal"] for item in teacher
                       if item["clause"] == index and item["proposal"] not in candidates]
            require(not missing, f"{row['id']}: teacher proposal is absent from generated candidates: {missing}")
            if answer is not None and answer not in candidates:
                miss_count += 1
                if len(misses) < 12:
                    misses.append({"id": row["id"], "clause": row["message"]["text"][start:end], "answer": answer})
        if progress is not None and len(ids) % 512 == 0:
            progress(len(ids))
    if progress is not None:
        progress(len(ids))
    require(ids, "dataset split is empty")
    return ({"rows": len(ids), "unique_snapshots": len(signatures), "clauses": sum(kinds.values()),
             "maps": dict(maps), "kinds": dict(kinds),
             "tags": dict(tags), "candidate_misses": miss_count, "miss_examples": misses}, ids, groups, signatures)
