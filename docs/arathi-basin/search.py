"""Search or verify the local Arathi Basin reference archive."""

import argparse
import csv
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import sys


ROOT = Path(__file__).resolve().parent
DEFAULT_MEDIA = Path(r"D:\Battleground Research\Arathi Basin")
PLACEMENT_TABLE = Path("documents/tbc-anniversary-69546/object-placements.csv")


def load(name):
    return json.loads((ROOT / name).read_text(encoding="utf-8"))


def words(value):
    return re.findall(r"\w+", value.casefold().replace("_", " "))


def sections(path):
    body = path.read_text(encoding="utf-8")
    headers = list(re.finditer(r"^#{1,3} (.+)$", body, flags=re.MULTILINE))
    for index, header in enumerate(headers):
        title = header[1]
        slug = re.sub(r"[^\w\- ]", "", title.casefold()).replace(" ", "-")
        end = headers[index + 1].start() if index + 1 < len(headers) else len(body)
        yield {
            "id": f"section.{path.stem}.{slug}",
            "title": title,
            "read": f"{path.name}#{slug}",
            "text": body[header.end():end].strip(),
        }


def records():
    layout = load("layout.json")
    groups = {
        "layout.json": layout["sites"] + layout["structures"] + layout["routes"],
        "scoring.json": load("scoring.json")["editions"],
        "presentation.json": load("presentation.json"),
        "models.json": load("models.json"),
        "survey.json": load("survey.json"),
        "survey-assets.json": load("survey-assets.json"),
    "fidelity.json": load("fidelity.json"),
    "local-detail.json": load("local-detail.json"),
        "media.json": load("media.json"),
        "sources.json": load("sources.json"),
    }
    for name, group in groups.items():
        for record in group:
            yield {"index_file": name, **record}
    for path in sorted(ROOT.glob("*.md")):
        yield from sections(path)


def placement_record(record_id, media_root):
    instance_id = record_id.removeprefix("placement.")
    if not instance_id.isascii() or not instance_id.isdecimal():
        return None
    path = media_root / PLACEMENT_TABLE
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["placement_id"] == instance_id:
                asset_id = f'legacy-asset.{row["file_data_id"]}'
                return {
                    "id": record_id,
                    "title": PurePosixPath(row["source_path"]).stem,
                    "editions": ["tbc-anniversary"],
                    "build": "2.5.6.69546",
                    "asset_id": asset_id,
                    "index_file": str(path),
                    **row,
                }
    return None


def rank(record, query):
    names = [
        record["title"], record["id"], *record.get("aliases", []),
    ]
    terms = set(words(json.dumps(record, ensure_ascii=False)))
    if not set(query) <= terms:
        return 0
    name_words = [words(name) for name in names]
    if query in name_words:
        return 100
    phrase = " ".join(query)
    if any(phrase in " ".join(name) for name in name_words):
        return 70
    named_words = {word for name in name_words for word in name}
    return 10 + 5 * len(set(query) & named_words)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify_file(id_, media_root, relative, metadata, problems):
    path = media_root / relative
    if not path.is_file():
        problems.append(f"{id_} missing {path}")
    elif path.stat().st_size != metadata["bytes"] or sha256(path) != metadata["sha256"]:
        problems.append(f"{id_} size or SHA-256 mismatch for {path}")


def reference_path(value):
    path = PurePosixPath(value)
    if not path.parts or path.is_absolute() or ".." in path.parts or ":" in value or "\\" in value:
        raise ValueError(f"invalid relative path {value!r}")
    return path


def verify(items, media_root):
    by_id = {}
    problems = []
    for item in items:
        key = item["id"]
        if key in by_id:
            problems.append(f"duplicate ID {key}")
        by_id[key] = item
    media_paths = set()
    read_sections = {item["read"] for item in items if item["id"].startswith("section.")}
    model_files = 0
    media_root_present = media_root.is_dir()
    for item in items:
        key = item["id"]
        links = [
            *item.get("source_ids", []), *item.get("media_ids", []),
            *item.get("model_ids", []),
            *(item[field] for field in ("site_id", "subject_id", "source_id", "media_id", "from", "to")
              if field in item),
        ]
        problems.extend(f"{key} references unknown ID {other}" for other in links if other not in by_id)
        if "read" in item:
            target = item["read"]
            if "#" in target and target not in read_sections:
                problems.append(f"{key} has a missing section {target}")
            elif not (ROOT / target.split("#", 1)[0]).is_file():
                problems.append(f"{key} has a missing document {target}")

        if item.get("index_file") == "models.json":
            try:
                relative = reference_path(item["file"])
                groups = [(reference_path(group["filename"]), group) for group in item["groups"]]
            except ValueError as error:
                problems.append(f"{key} {error}")
                continue
            if media_root_present:
                verify_file(key, media_root, relative, item, problems)
                for filename, group in groups:
                    verify_file(key, media_root, relative.parent / filename, group, problems)
                model_files += len(groups) + 1

        if item.get("index_file") != "media.json":
            continue
        try:
            relative = reference_path(item["path"])
        except ValueError as error:
            problems.append(f"{key} {error}")
            continue
        if relative in media_paths:
            problems.append(f"{key} duplicates media path {relative}")
        media_paths.add(relative)
        if media_root_present:
            verify_file(key, media_root, relative, item, problems)

    with (ROOT / "timing.csv").open(encoding="utf-8", newline="") as stream:
        timing = list(csv.DictReader(stream))
    for line, row in enumerate(timing, start=2):
        if row["source_id"] not in by_id:
            problems.append(f"timing.csv line {line} has unknown source ID")
        if int(row["new_score"]) - int(row["previous_score"]) != int(row["delta"]):
            problems.append(f"timing.csv line {line} has inconsistent score math")

    return {
        "status": "failed" if problems else "passed",
        "records_and_sections": len(items),
        "timing_rows": len(timing),
        "media_entries": len(media_paths),
        "model_files_checked": model_files,
        "media_root": str(media_root),
        "media_checked": media_root_present,
        "problems": problems,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("query", nargs="*", help="words or phrases; all words must match")
    query_mode = parser.add_mutually_exclusive_group()
    query_mode.add_argument("--id", help="show one complete record by ID")
    query_mode.add_argument("--verify", action="store_true", help="check references and available media hashes")
    parser.add_argument("--edition", help="filter by tagged edition, for example classic or blitz")
    parser.add_argument("--limit", type=int, default=12)
    parser.add_argument("--media-root", type=Path, default=DEFAULT_MEDIA)
    parser.add_argument("--json", action="store_true", help="return machine-readable records")
    args = parser.parse_args()
    items = list(records())
    if args.verify:
        receipt = verify(items, args.media_root)
        print(json.dumps(receipt, indent=2, ensure_ascii=False))
        return int(receipt["status"] != "passed")
    if args.id:
        matches = [record for record in items if record["id"] == args.id]
        if not matches and args.id.startswith("placement."):
            try:
                match = placement_record(args.id, args.media_root)
            except FileNotFoundError:
                print(f"Placement lookup needs the drive table at {args.media_root / PLACEMENT_TABLE}.", file=sys.stderr)
                match = None
            matches = [match] if match else []
    else:
        query = words(" ".join(args.query))
        if not query:
            parser.error("supply a query, --id or --verify")
        if args.limit < 1:
            parser.error("--limit must be positive")
        if args.edition:
            items = [record for record in items if args.edition.casefold() in record.get("editions", [])]
        scored = [(rank(record, query), record) for record in items]
        scored.sort(key=lambda match: (-match[0], match[1]["id"]))
        matches = [record for score, record in scored if score > 0][:args.limit]
    if args.json or args.id:
        print(json.dumps(matches, indent=2, ensure_ascii=False))
    else:
        for match in matches:
            print(f'{match["id"]}  {match["title"]}')
            for field in ("summary", "scope", "path", "url", "read"):
                if field in match:
                    print(f"  {match[field]}")
            if "read" not in match and "index_file" in match:
                print(f'  {match["index_file"]}')
    return 0 if matches else 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    raise SystemExit(main())
