"""Expand separately authored teacher corpora to validated, deduplicated training shards."""

import argparse
from collections import Counter, defaultdict
from contextlib import ExitStack, contextmanager
from importlib import import_module
import json
from pathlib import Path
import random
import shutil
import time

from chat import HERE, OUTPUT, output_path, write_json
from data import (Catalog, FALLBACKS, build_candidates, clauses, normalized_text, read_rows, require,
                  sha256, shard_paths, snapshot_fingerprint, validate_row)


SOURCES = ("field", "threads", "bots")


def assert_grounded(row, catalog):
    for (start, end), answer in zip(clauses(row["message"]["text"]), row["answers"]):
        if answer is not None and answer["kind"] not in FALLBACKS:
            proposals, _ = build_candidates(row, catalog, start, end)
            require(answer in proposals, f"{row['id']}: unreachable answer for "
                    f"{row['message']['text'][start:end]!r}: {answer}")


def teacher_rows(catalog, seed, per_template, large_per_source):
    for index, source in enumerate(SOURCES):
        module = import_module(f"teacher_{source}")
        yield source, module.rows(catalog, random.Random(seed + index), per_template=per_template)
    if large_per_source:
        for index, source in enumerate(SOURCES):
            module = import_module(f"teacher_{source}_large")
            yield source, module.rows(catalog, random.Random(seed + len(SOURCES) + index), limit=large_per_source)


@contextmanager
def corpus_directory(out):
    require(not out.exists(), "use a fresh --out directory")
    staged = out.with_name(out.name + ".partial").resolve()
    require(staged.parent == out.parent and not staged.exists(), f"staging directory already exists: {staged}")
    staged.mkdir(parents=True)
    try:
        yield staged
        staged.replace(out)
    except (Exception, KeyboardInterrupt):
        if staged.is_dir():
            shutil.rmtree(staged)
        raise


def expand(args, catalog, destination, reserved, reserved_clauses):
    started = time.perf_counter()
    ids, fingerprints, texts, groups = set(), set(), set(), set()
    source_stats = defaultdict(Counter)
    source_texts = defaultdict(set)
    source_groups = defaultdict(set)
    by_map, by_kind, by_tag = Counter(), Counter(), Counter()
    duplicates, excluded = Counter(), Counter()
    num_rows = 0
    with ExitStack() as writer:
        for source, rows in teacher_rows(catalog, args.seed, args.per_template, args.large_per_source):
            for row in rows:
                validate_row(row, catalog, True)
                require(row["map"] != "timberline", f"{row['id']}: Timberline is reserved for evaluation")
                require(row["id"] not in ids, f"duplicate snapshot ID {row['id']}")
                ids.add(row["id"])
                original = row["message"]["text"]
                text = normalized_text(original)
                if text in reserved or any(normalized_text(original[start:end]) in reserved_clauses
                                           for start, end in clauses(original)):
                    excluded[source] += 1
                    continue
                fingerprint = snapshot_fingerprint(row)
                if fingerprint in fingerprints:
                    duplicates[source] += 1
                    continue
                assert_grounded(row, catalog)
                fingerprints.add(fingerprint)
                texts.add(text)
                groups.add(row["group"])
                source_texts[source].add(text)
                source_groups[source].add(row["group"])
                source_stats[source]["rows"] += 1
                by_map[row["map"]] += 1
                by_kind.update(answer["kind"] for answer in row["answers"] if answer is not None)
                by_tag.update(row.get("tags", []))
                if num_rows % args.shard_size == 0:
                    writer.close()
                    shard = destination / f"teacher-{num_rows // args.shard_size:04}.jsonl"
                    stream = writer.enter_context(shard.open("x", encoding="utf-8"))
                stream.write(json.dumps(row, ensure_ascii=False, separators=(",", ":")) + "\n")
                num_rows += 1
                if num_rows % 100000 == 0:
                    print(f"Validated {num_rows:,} snapshots", flush=True)
    require(num_rows >= args.minimum, f"teacher corpus has only {num_rows} unique snapshots")
    return {"rows": num_rows, "unique_normalized_messages": len(texts), "scenario_groups": len(groups),
            "shards": (num_rows + args.shard_size - 1) // args.shard_size,
            "candidate_misses": 0, "seconds": round(time.perf_counter() - started, 2),
            "seed": args.seed, "per_template": args.per_template, "large_per_source": args.large_per_source,
            "catalog_revision": catalog.revision, "catalog_sha256": sha256(catalog.path),
            "reserved_evaluation_messages": len(reserved),
            "reserved_evaluation_clauses": len(reserved_clauses),
            "by_source": {source: {**stats, "duplicates": duplicates[source],
                                   "matches_evaluation_text": excluded[source],
                                   "unique_normalized_messages": len(source_texts[source]),
                                   "scenario_groups": len(source_groups[source])}
                          for source, stats in source_stats.items()},
            "by_map": dict(by_map), "by_kind": dict(by_kind), "by_tag": dict(by_tag)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=OUTPUT / "teacher-corpus")
    parser.add_argument("--exclude", nargs="+", help="evaluation shards whose normalized messages to reserve")
    parser.add_argument("--seed", type=int, default=41)
    parser.add_argument("--shard-size", type=int, default=5000)
    parser.add_argument("--per-template", type=int, default=320, help="maximum examples per authored template and map")
    parser.add_argument("--large-per-source", type=int, default=0, help="add up to this many composed rows per style")
    parser.add_argument("--minimum", type=int, default=100000, help="required number of distinct snapshots")
    args = parser.parse_args()
    try:
        require(min(args.shard_size, args.per_template, args.minimum) > 0, "corpus counts must be positive")
        require(args.large_per_source >= 0, "--large-per-source cannot be negative")
        catalog = Catalog(HERE / "catalog.json")
        out = output_path(args.out)
        reserved, reserved_clauses = set(), set()
        if args.exclude:
            for row in read_rows(shard_paths(args.exclude), catalog):
                text = row["message"]["text"]
                reserved.add(normalized_text(text))
                reserved_clauses.update(normalized_text(text[start:end]) for start, end in clauses(text))
        with corpus_directory(out) as staged:
            destination = staged / "train"
            destination.mkdir()
            summary = expand(args, catalog, destination, reserved, reserved_clauses)
            write_json(staged / "coverage.json", summary)
        print(json.dumps(summary, indent=2))
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.exit(1, f"teacher corpus: {error}\n")


if __name__ == "__main__":
    main()
