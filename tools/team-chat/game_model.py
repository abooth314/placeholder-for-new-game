"""Freeze and serve an offline checkpoint for the native game's team chat."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile

from data import Catalog, clauses, mentions, require, sha256, validate_row


HERE = Path(__file__).resolve().parent
RUNTIME_FILES = ("game_model.py", "model.py", "data.py")
CONFIG_FILES = ("config.json", "tokenizer.json", "tokenizer_config.json", "special_tokens_map.json")
NEW_ROLES = {
    "soldier": ["soldier", "swordsman", "infantry"],
    "tank": ["tank", "oathkeeper", "frontliner"],
    "arcanist": ["arcanist", "mage"],
}
PROTOCOL = 1
DIRECT_SUPPORT = re.compile(
    r"(?:need|(?:i|we) need|send|can (?:i|we) get|could (?:i|we) get)\s+(?:(?:a|an|some)\s+)?(?P<needed>.+?)"
    r"|(?:can|could)\s+(?:(?:a|an)\s+)?(?P<asked>.+?)\s+(?:help|support|back)\s+(?:me|us)(?:\s+up)?"
    r"|(?P<addressed>.+?)\s+(?:please\s+)?(?:help|support)(?:\s+(?:me|us))?",
    re.IGNORECASE,
)
SUPPORT_DESTINATION = re.compile(r"\s+(?:at|to|in|near|by|over at)\s+(.+)$", re.IGNORECASE)
COUNTED_INCOMING = re.compile(r"(?:(?:/)?inc\s+(.+?)\s+(\d{1,2})|(?:/)?inc\s+(\d{1,2})\s+(.+)"
                              r"|(\d{1,2})\s+inc\s+(.+))", re.IGNORECASE)
RETRACT_LINES = {"nvm", "never mind", "nevermind", "scratch that", "cancel that"}


def write_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def freeze(args):
    from chat import compatible, offline_environment, output_path

    offline_environment()
    from model import read_checkpoint

    checkpoint = read_checkpoint(args.checkpoint)
    metadata = checkpoint["metadata"]
    compatible(args.base, metadata)
    source = Catalog(args.catalog)
    require(sha256(source.path) == metadata["catalog_sha256"], "checkpoint expects a different training catalog")
    out = output_path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    catalog = source.data
    catalog["roles"] = {**NEW_ROLES, **catalog["roles"]}
    catalog["kinds"]["request.support"]["fields"]["site"] = "site?"
    catalog["revision"] += "-live"
    with tempfile.TemporaryDirectory(prefix=".freeze-", dir=out) as temp:
        stage = Path(temp) / "bundle"
        stage.mkdir()
        shutil.copyfile(args.checkpoint, stage / "weights.pt")
        for name in RUNTIME_FILES:
            shutil.copyfile(HERE / name, stage / name)
        for name in CONFIG_FILES:
            shutil.copyfile(args.base / name, stage / name)
        write_json(stage / "catalog.json", catalog)
        Catalog(stage / "catalog.json")
        hashes = {path.name: sha256(path) for path in sorted(stage.iterdir())}
        require(hashes["weights.pt"] == args.checkpoint_sha256, "checkpoint changed while freezing")
        require(all(hashes[name] == metadata["base_files"][name] for name in CONFIG_FILES),
                "base files changed while freezing")
        digest = hashlib.sha256(json.dumps(hashes, sort_keys=True).encode("utf-8")).hexdigest()
        bundle = out / ("bundle-" + digest[:20])
        if bundle.exists():
            require(all(sha256(bundle / name) == expected for name, expected in hashes.items()),
                    "existing frozen bundle differs from its content hash")
        else:
            stage.rename(bundle)
        manifest = {
            "protocol": PROTOCOL, "model_id": metadata["model_id"], "catalog_version": catalog["revision"],
            "python": str(Path(sys.executable).absolute()), "bundle": bundle.name, "files": hashes,
            "checkpoint_origin": str(args.checkpoint.resolve()), "device": args.device,
            "min_logit": 0.0, "min_margin": 0.35, "report_margin": 1.0,
        }
        staged_manifest = Path(temp) / "model.json"
        write_json(staged_manifest, manifest)
        staged_manifest.replace(out / "model.json")
    print(out / "model.json")


def emit(payload):
    data = json.dumps(payload, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    sys.stdout.buffer.write(data.encode("utf-8") + b"\n")
    sys.stdout.buffer.flush()


def exact_site(catalog, map_id, name):
    return next((site for site, aliases in catalog.maps[map_id].items()
                 if name.casefold() in (alias.casefold() for alias in aliases)), None)


def ground_direct_calls(output, row, catalog):
    """Preserve the native incoming shorthand and explicit role requests in context."""
    text = row["message"]["text"]
    for (start, end), result in zip(clauses(text), output["clauses"]):
        line = text[start:end].strip(" .!?;")
        if line.casefold() in RETRACT_LINES:
            reports = [report for report in row.get("reports", [])
                       if report["owner"] == row["message"]["speaker"] and report.get("age_ms", 0) <= 8000]
            previous = next((item for item in reversed(row.get("history", []))
                             if item["speaker"] == row["message"]["speaker"]), {})
            if len(reports) == 1 and reports[0].get("message_id") == previous.get("id"):
                report = reports[0]
                result["grounded_proposal"] = {
                    "kind": "report.retract", "report": {"report_id": report["id"], "expected_revision": report["revision"]}}
                continue
        if incoming := COUNTED_INCOMING.fullmatch(line):
            name_before, number_after, number_middle, name_after, number_first, name_last = incoming.groups()
            site = exact_site(catalog, row["map"], name_before or name_after or name_last)
            number = int(number_after or number_middle or number_first)
            # Keep the admitted compact call syntax even when its context confuses the scorer.
            if site and 1 <= number <= 40:
                result["grounded_proposal"] = {
                    "kind": "report.incoming", "site": site, "count": {"min": number, "max": number}}
                continue
        explicit_site = None
        location = SUPPORT_DESTINATION.search(line)
        if location:
            explicit_site = exact_site(catalog, row["map"], location[1])
            if explicit_site:
                line = line[:location.start()]
        wording = DIRECT_SUPPORT.fullmatch(line)
        requested = next((value for value in wording.groups() if value), "").casefold() if wording else ""
        role = next((role for role, aliases in catalog.roles.items()
                     if requested in (alias.casefold() for alias in aliases)), None)
        if role:
            result["grounded_proposal"] = {"kind": "request.support", "role": role}
            if explicit_site:
                result["grounded_proposal"]["site"] = explicit_site
        proposal = result.get("proposal", {})
        if proposal.get("kind") == "request.support" and not mentions(line, catalog.site_patterns[row["map"]]):
            # Implicit locations are actionable when the speaker explicitly asks for help.
            directed_help = requested in {"help", "support", "backup", "heals", "healing"} or re.fullmatch(
                r"(?:please )?(?:help|support) (?:me|us)|(?:any|need) (?:heals|healing)|come help (?:me|us)",
                line, re.IGNORECASE)
            if not (explicit_site or role or directed_help):
                result["withhold"] = "ungrounded_support"


def serve(manifest_path):
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        require(manifest["protocol"] == PROTOCOL and manifest["bundle"] == HERE.name,
                "worker does not match the declared frozen bundle")
        expected_files = {*RUNTIME_FILES, *CONFIG_FILES, "weights.pt", "catalog.json"}
        require(set(manifest["files"]) == expected_files, "missing or unexpected frozen files")
        for name, expected in manifest["files"].items():
            require(sha256(HERE / name) == expected, f"frozen file failed SHA-256 verification: {name}")
        os.environ.update(HF_HOME=str(HERE / "cache"), HF_HUB_OFFLINE="1", HF_HUB_DISABLE_TELEMETRY="1",
                          TRANSFORMERS_OFFLINE="1", TOKENIZERS_PARALLELISM="false")
        from model import choose_device, envelope, load_checkpoint, predict_rows, read_checkpoint

        device = choose_device(manifest["device"], 2)
        catalog = Catalog(HERE / "catalog.json")
        checkpoint = read_checkpoint(HERE / "weights.pt")
        model_id = checkpoint["metadata"]["model_id"]
        require(model_id == manifest["model_id"] and catalog.revision == manifest["catalog_version"],
                "model or catalog identity does not match the manifest")
        model = load_checkpoint(HERE, checkpoint, device)
        del checkpoint
        emit({"event": "ready", "protocol": PROTOCOL, "model_id": model_id, "device": str(device),
              "catalog_version": catalog.revision, "weights_sha256": manifest["files"]["weights.pt"]})
    except Exception as error:
        emit({"event": "failed", "error": str(error)})
        return 1

    while line := sys.stdin.buffer.readline(32_769):
        if len(line) > 32_768:
            emit({"event": "failed", "error": "chat snapshot exceeds the pipe message limit"})
            return 1
        row = {}
        try:
            row = json.loads(line)
            validate_row(row, catalog, labeled=False)
            _, result = next(predict_rows(model, [row], catalog, 32, device, manifest["min_logit"],
                                          manifest["min_margin"], manifest["report_margin"]))
            output = envelope(row, result, catalog, model_id, 3)
            ground_direct_calls(output, row, catalog)
            emit(output)
        except Exception as error:
            emit({"context_snapshot_id": row.get("id") if isinstance(row, dict) else None, "error": str(error)})
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    frozen = commands.add_parser("freeze")
    frozen.add_argument("--checkpoint", type=Path, required=True)
    frozen.add_argument("--out", type=Path, default=HERE.parent.parent / "out/team-chat/game-model")
    frozen.add_argument("--base", type=Path, default=HERE.parent.parent / "out/team-chat/setup/ettin-32m")
    frozen.add_argument("--catalog", type=Path, default=HERE / "catalog.json")
    frozen.add_argument("--device", choices=("cpu", "cuda", "auto"), default="cpu")
    service = commands.add_parser("serve")
    service.add_argument("manifest", type=Path)
    args = parser.parse_args()
    if args.command == "serve":
        return serve(args.manifest)
    args.checkpoint_sha256 = sha256(args.checkpoint)
    freeze(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
