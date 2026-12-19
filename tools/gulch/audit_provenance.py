"""Check Timberline asset coverage, shared aliases and optional reference hashes."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def icon_records(value):
    if isinstance(value, list):
        for item in value:
            yield from icon_records(item)
    elif isinstance(value, dict):
        if "id" in value and "gulch:" in json.dumps(value):
            yield value["id"]
        else:
            for item in value.values():
                yield from icon_records(item)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-root", type=Path, help="Optional read-only Warsong archive to hash-check")
    parser.add_argument("--output", type=Path, help="JSON receipt inside this repository")
    args = parser.parse_args()
    manifest = load(ROOT / "src/modes/gulch/provenance.json")
    reference = load(ROOT / "docs/warsong-gulch/reference-index.json")
    errors = []
    covered = {}
    for group in manifest["visual_groups"]:
        if group.get("provenance") != "project-authored-recreation" or not group.get("copyright_sensitive"):
            errors.append(f"Unflagged recreation group: {group['id']}")
        for asset in group["assets"]:
            if asset["id"] in covered:
                errors.append(f"Repeated visual ID: {asset['id']}")
            covered[asset["id"]] = asset
    pack = load(ROOT / "assets/gulch/pack.json")
    actual = set()
    for filename in pack["files"]:
        actual.update(v["id"] for v in load(ROOT / "assets/gulch" / filename).get("visuals", []))
    errors.extend(f"Missing visual inventory: {v}" for v in sorted(actual - covered.keys()))
    errors.extend(f"Retired visual inventory: {v}" for v in sorted(covered.keys() - actual))
    media_ids = {r["id"] for r in reference["media"]}
    source_ids = {r["id"] for r in reference["sources"]}
    for group in manifest["visual_groups"] + manifest["records"]:
        for path in group["paths"]:
            resolved = (ROOT / path).resolve()
            if not resolved.is_relative_to(ROOT) or not resolved.exists():
                errors.append(f"Missing or escaping inventory path: {path}")
        for record in [group] + group.get("assets", []):
            for reference_id in record.get("reference_ids", []):
                if reference_id not in media_ids:
                    errors.append(f"Unresolved reference: {record['id']} -> {reference_id}")
    shared = next(r for r in manifest["records"] if r["id"] == "shared.icon-recipes-and-aliases")
    icon_ids = set(icon_records(load(ROOT / "assets/icons/icon_recipes.json")))
    documented = set(shared["record_ids"])
    errors.extend(f"Uninventoried shared icon/alias: {v}" for v in sorted(icon_ids - documented))
    errors.extend(f"Retired shared icon/alias: {v}" for v in sorted(documented - icon_ids))
    checked = 0
    for media in reference["media"]:
        for source_id in media["source_ids"]:
            if source_id not in source_ids:
                errors.append(f"Missing source record: {source_id}")
        if args.reference_root:
            refroot = args.reference_root.resolve()
            path = (refroot / media["path"]).resolve()
            if not path.is_relative_to(refroot) or not path.is_file():
                errors.append(f"Missing reference file: {media['path']}")
            elif hashlib.sha256(path.read_bytes()).hexdigest() != media["sha256"]:
                errors.append(f"Reference checksum mismatch: {media['id']}")
            else:
                checked += 1
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    if "PATTERN warsong-gulch EXCLUDE" not in cmake:
        errors.append("Research docs must be excluded from the runtime docs install")
    if not manifest.get("distribution_review_required") or manifest.get("public_license_assigned"):
        errors.append("Missing release review flag or unexpected public license assignment")
    receipt = dict(schema=1, visual_asset_ids=len(actual), shared_icon_records=len(icon_ids),
                   integration_groups=len(manifest["records"]), reference_records=len(media_ids),
                   checked_reference_hashes=checked, errors=errors)
    payload = json.dumps(receipt, indent=2) + "\n"
    if args.output:
        path = args.output.resolve()
        if not path.is_relative_to(ROOT):
            parser.error("Receipt output must stay inside this repository")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(payload, encoding="utf-8")
    print(payload, end="")
    raise SystemExit(bool(errors))


if __name__ == "__main__":
    main()
