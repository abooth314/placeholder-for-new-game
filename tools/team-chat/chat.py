"""Validate, train, evaluate, and try the offline team-chat interpreter."""

import argparse
from itertools import islice
import json
import math
import os
from pathlib import Path
import sys
import time

from data import (Catalog, VERSION, inspect_rows, read_rows, require, sha256, shard_paths, shuffled_rows,
                  training_rows, validate_row)
from progress import TrainingProgress


HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUTPUT = ROOT / "out" / "team-chat"
DEFAULT_BASE = OUTPUT / "setup" / "ettin-32m"


def write_json(path, payload):
    path.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def output_path(path):
    result = Path(path).resolve()
    require(result.is_relative_to(ROOT), f"output must be inside the repository: {result}")
    return result


def offline_environment():
    cache = OUTPUT / "runtime-cache"
    cache.mkdir(parents=True, exist_ok=True)
    os.environ.update(HF_HOME=str(cache), HF_HUB_OFFLINE="1", HF_HUB_DISABLE_TELEMETRY="1",
                      TRANSFORMERS_OFFLINE="1", TOKENIZERS_PARALLELISM="false")


def compatible(base, metadata):
    for name, expected in metadata["base_files"].items():
        require(sha256(base / name) == expected, f"checkpoint expects a different {name} in --base")


def check_base(base):
    if base.resolve() == DEFAULT_BASE:
        from setup import MODEL_FILES

        for name, expected in MODEL_FILES.items():
            require(sha256(base / name) == expected, f"default base failed SHA-256 verification: {name}")


def check_split(train, validation):
    train_stats, train_ids, train_groups, train_signatures = train
    val_stats, val_ids, val_groups, val_signatures = validation
    ids = train_ids & val_ids
    groups = train_groups & val_groups
    require(not ids, f"train and validation share snapshot IDs: {', '.join(sorted(ids)[:5])}")
    require(not groups, f"train and validation share scenario groups: {', '.join(sorted(groups)[:5])}")
    require(not train_signatures & val_signatures, "train and validation share an equivalent chat snapshot")
    require(train_stats["clauses"] and val_stats["clauses"], "both splits need labeled clauses")
    require(not train_stats["candidate_misses"],
            f"training contains unreachable labels: {train_stats['miss_examples']}")


def train(args, catalog):
    out = output_path(args.out)
    require(not out.exists() or (out.is_dir() and not any(out.iterdir())), "use an empty --out for a new run")
    out.mkdir(parents=True, exist_ok=True)
    progress = TrainingProgress(out, args.first_epoch + args.epochs - 1, args.device, args.progress_interval,
                                args.expected_examples, args.first_epoch)
    progress.phase("Loading training runtime")
    try:
        train_run(args, catalog, out, progress)
    except KeyboardInterrupt:
        progress.finish("interrupted")
        raise
    except Exception as error:
        progress.finish("failed", error=str(error))
        raise


def train_run(args, catalog, out, progress):
    offline_environment()
    from model import (Ranker, choose_device, evaluate, load_checkpoint, new_optimizer, predict_rows,
                       read_checkpoint, save_checkpoint, seed_training, train_epoch, training_pairs)

    if args.validation and args.holdout_map:
        raise ValueError("choose a separate --validation dataset or --holdout-map")
    require(args.validation or args.holdout_map, "training requires --validation or --holdout-map")
    train_shards = shard_paths(args.data)
    val_shards = shard_paths(args.validation) if args.validation else train_shards
    holdout = set(args.holdout_map or [])
    require(holdout <= catalog.maps.keys(), f"unknown holdout maps: {holdout - catalog.maps.keys()}")
    progress.phase("Checking training data", phase_unit="examples", phase_total=args.expected_examples)
    train_split = inspect_rows(read_rows(train_shards, catalog, excluded=holdout), catalog, progress.tick)
    progress.phase("Checking validation data")
    val_split = inspect_rows(read_rows(val_shards, catalog, included=holdout), catalog)
    check_split(train_split, val_split)
    train_stats, val_stats = train_split[0], val_split[0]
    del train_split, val_split
    require(args.expected_examples is None or args.expected_examples == train_stats["rows"],
            "training row count differs from --expected-examples")

    device = choose_device(args.device, args.threads)
    progress.phase("Loading model", device=str(device), total_examples=train_stats["rows"])
    if args.bf16:
        import torch

        require(device.type == "cuda" and torch.cuda.is_bf16_supported(), "--bf16 needs a supported CUDA device")
    rng = seed_training(args.seed)
    checkpoint_origin = str(args.base)
    base_weight_hash = None
    if args.init:
        checkpoint = read_checkpoint(args.init)
        compatible(args.base, checkpoint["metadata"])
        require(args.max_tokens == checkpoint["metadata"]["max_tokens"], "--max-tokens differs from --init")
        model = load_checkpoint(args.base, checkpoint, device)
        checkpoint_origin = str(args.init)
        base_weight_hash = checkpoint["metadata"].get("base_weight_sha256")
    else:
        check_base(args.base)
        model = Ranker(args.base, args.max_tokens).to(device)
        for filename in ("model.safetensors", "pytorch_model.bin"):
            weight_path = args.base / filename
            if weight_path.is_file():
                base_weight_hash = sha256(weight_path)
                break
    optimizer = new_optimizer(model, args.encoder_lr, args.head_lr, args.weight_decay)
    all_shards = sorted(set(train_shards + val_shards))
    progress.phase("Recording training inputs", phase_unit="files", phase_total=len(all_shards))
    shard_hashes = {}
    for number, path in enumerate(all_shards, 1):
        shard_hashes[str(path)] = sha256(path)
        progress.tick(number)
    metadata = {"model_id": out.name, "max_tokens": args.max_tokens, "catalog_revision": catalog.revision,
                "catalog_sha256": sha256(catalog.path),
                "base_files": {name: sha256(args.base / name) for name in ("config.json", "tokenizer.json",
                                                                         "tokenizer_config.json", "special_tokens_map.json")},
                "checkpoint_origin": checkpoint_origin, "base_weight_sha256": base_weight_hash}
    write_json(out / "run.json",
               {**metadata, "device": str(device), "train": train_stats, "validation": val_stats,
                "holdout_maps": sorted(holdout), "train_shards": [str(path) for path in train_shards],
                "validation_shards": [str(path) for path in val_shards],
                "shard_hashes": shard_hashes,
                "hyperparameters": {key: getattr(args, key) for key in
                                    ("seed", "epochs", "batch_size", "negatives", "shuffle_buffer", "teacher_weight",
                                     "encoder_lr", "head_lr", "weight_decay", "min_logit", "min_margin",
                                     "report_margin", "bf16", "first_epoch", "keep_every")}})
    print(f"{device}: {train_stats['rows']} training snapshots, {val_stats['rows']} validation snapshots", flush=True)
    probe = list(islice(shuffled_rows(training_rows(train_shards, catalog, holdout, rng),
                                     args.shuffle_buffer, rng), args.train_probe))
    best = None
    final_epoch = args.first_epoch + args.epochs - 1
    for epoch in range(args.first_epoch, final_epoch + 1):
        progress.phase(f"Training epoch {epoch}/{final_epoch}", epoch=epoch, phase_unit="examples",
                       phase_total=train_stats["rows"], examples_processed=0, pairs_processed=0, loss=None,
                       epoch_end_elapsed_seconds=None)
        examples = 0

        def row_done():
            nonlocal examples
            examples += 1

        def batch_done(count, loss):
            progress.tick(examples, examples_processed=examples, pairs_processed=count, loss=loss)

        rows = shuffled_rows(training_rows(train_shards, catalog, holdout, rng), args.shuffle_buffer, rng)
        pairs = training_pairs(rows, catalog, args.negatives, args.teacher_weight, rng, row_done)
        stats = train_epoch(model, optimizer, pairs, args.batch_size, device, args.bf16, batch_done)
        end_seconds = round(progress.elapsed(), 1)
        end_time = time.time()
        epoch_metadata = {**metadata, "epoch": epoch, "model_id": f"{out.name}-epoch-{epoch}"}
        progress.phase(f"Saving checkpoint for epoch {epoch}/{final_epoch}", examples_processed=examples,
                       pairs_processed=stats["pairs"], loss=stats["pair_loss"], epoch_end_elapsed_seconds=end_seconds)
        if args.keep_every and epoch % args.keep_every == 0:
            save_checkpoint(out / f"epoch-{epoch:04}.pt", model, epoch_metadata)
        save_checkpoint(out / "last.pt", model, epoch_metadata)
        progress.phase(f"Validating epoch {epoch}/{final_epoch}")
        validation = read_rows(val_shards, catalog, included=holdout)
        scores = evaluate(predict_rows(model, validation, catalog, args.batch_size, device,
                                       args.min_logit, args.min_margin, args.report_margin))
        receipt = {"epoch": epoch, "train": stats, "validation": scores,
                   "epoch_end_elapsed_seconds": end_seconds, "epoch_end_unix_seconds": end_time}
        if probe:
            receipt["train_probe"] = evaluate(predict_rows(model, probe, catalog, args.batch_size, device,
                                                           args.min_logit, args.min_margin, args.report_margin))["totals"]
        totals = scores["totals"]
        key = (totals["exact"], -totals.get("false_action", 0), -totals.get("false_cancellation", 0))
        if best is None or key > best:
            best = key
            save_checkpoint(out / "best.pt", model, epoch_metadata)
            write_json(out / "best-validation.json", receipt)
        with (out / "curve.jsonl").open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(receipt, ensure_ascii=False) + "\n")
        print(f"Epoch {epoch} | train loss {stats['pair_loss']:.4f} | "
              f"validation exact {totals['exact']}/{totals['clauses']} | "
              f"false actions {totals.get('false_action', 0)}", flush=True)
    progress.finish("complete", validation=totals, best_checkpoint="best.pt")


def run_model(args, catalog):
    offline_environment()
    from model import choose_device, envelope, evaluate, load_checkpoint, predict_rows, read_checkpoint

    device = choose_device(args.device, args.threads)
    checkpoint = read_checkpoint(args.checkpoint)
    compatible(args.base, checkpoint["metadata"])
    model = load_checkpoint(args.base, checkpoint, device)
    model_id = checkpoint["metadata"]["model_id"]
    if args.command == "try":
        if args.context:
            rows = list(islice(read_rows(shard_paths([args.context]), catalog, labeled=False), 2))
            require(len(rows) == 1, "--context must contain one snapshot")
            row = rows[0]
            row.pop("answers", None)
            row.pop("teacher", None)
        else:
            row = {"schema_version": VERSION, "id": "try", "group": "try", "map": args.map,
                   "message": {"id": "try", "speaker": args.speaker, "text": args.text}}
        row["message"]["text"] = args.text
        validate_row(row, catalog, False)
        rows = iter([row])
    else:
        rows = read_rows(shard_paths(args.data), catalog, labeled=args.command == "evaluate")
    predictions = predict_rows(model, rows, catalog, args.batch_size, device, args.min_logit, args.min_margin,
                               args.report_margin)
    if args.command == "evaluate":
        if args.errors:
            errors = output_path(args.errors)
            errors.parent.mkdir(parents=True, exist_ok=True)
            with errors.open("x", encoding="utf-8") as stream:
                result = evaluate(predictions, stream)
        else:
            result = evaluate(predictions)
        if args.report:
            report = output_path(args.report)
            report.parent.mkdir(parents=True, exist_ok=True)
            with report.open("x", encoding="utf-8") as stream:
                json.dump(result, stream, indent=2, ensure_ascii=False)
                stream.write("\n")
        print(json.dumps(result if not args.report else {"totals": result["totals"], "exact_rate": result["exact_rate"]},
                         ensure_ascii=False, indent=2))
    else:
        for row, result in predictions:
            output = envelope(row, result, catalog, model_id, args.top)
            print(json.dumps(output, ensure_ascii=False, indent=2 if args.command == "try" else None))


def runtime_options(parser):
    parser.add_argument("--base", type=Path, default=DEFAULT_BASE, help="local encoder and tokenizer directory")
    parser.add_argument("--device", choices=("auto", "cuda", "cpu"), default="auto")
    parser.add_argument("--threads", type=int, default=4, help="PyTorch CPU thread budget")
    parser.add_argument("--batch-size", type=int, default=32)
    parser.add_argument("--min-logit", type=float, default=0, help="abstain below this raw score")
    parser.add_argument("--min-margin", type=float, default=0.35, help="abstain below this raw runner-up gap")
    parser.add_argument("--report-margin", type=float, help="optionally require a larger gap between report targets")


def cli():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, default=HERE / "catalog.json")
    commands = parser.add_subparsers(dest="command", required=True)
    check = commands.add_parser("validate", help="check answer schema and candidate coverage without PyTorch")
    check.add_argument("data", nargs="+")
    fitting = commands.add_parser("train", help="distill labeled JSONL shards into an encoder checkpoint")
    fitting.add_argument("data", nargs="+", help="JSONL shards or directories")
    fitting.add_argument("--validation", nargs="+")
    fitting.add_argument("--holdout-map", action="append")
    fitting.add_argument("--out", type=Path, required=True)
    fitting.add_argument("--init", type=Path, help="warm start a new run from an existing checkpoint")
    fitting.add_argument("--epochs", type=int, default=6)
    fitting.add_argument("--first-epoch", type=int, default=1, help="epoch number to display for the first pass")
    fitting.add_argument("--seed", type=int, default=31)
    fitting.add_argument("--max-tokens", type=int, default=256)
    fitting.add_argument("--negatives", type=int, default=8)
    fitting.add_argument("--shuffle-buffer", type=int, default=4096)
    fitting.add_argument("--train-probe", type=int, default=64, help="fixed labeled training sample for learning curves")
    fitting.add_argument("--teacher-weight", type=float, default=0.25)
    fitting.add_argument("--encoder-lr", type=float, default=3e-5, help="0 freezes the encoder")
    fitting.add_argument("--head-lr", type=float, default=3e-4)
    fitting.add_argument("--weight-decay", type=float, default=0.01)
    fitting.add_argument("--bf16", action="store_true", help="use mixed precision for training on a supported CUDA GPU")
    fitting.add_argument("--keep-every", type=int, default=0, help="save an extra checkpoint every N epochs")
    fitting.add_argument("--expected-examples", type=int, help="show preflight progress using this known row count")
    fitting.add_argument("--progress-interval", type=float, default=2, help="seconds between status file updates")
    runtime_options(fitting)
    for command in ("evaluate", "predict", "try"):
        model = commands.add_parser(command)
        model.add_argument("--checkpoint", type=Path, required=True)
        runtime_options(model)
        if command == "try":
            model.add_argument("text")
            model.add_argument("--map", default="coppermere")
            model.add_argument("--speaker", default="You")
            model.add_argument("--context", help="single JSONL snapshot whose current text to replace")
        else:
            model.add_argument("data", nargs="+")
        if command == "evaluate":
            model.add_argument("--report", type=Path)
            model.add_argument("--errors", type=Path)
        else:
            model.add_argument("--top", type=int, default=3)
    args = parser.parse_args()
    try:
        catalog = Catalog(args.catalog)
        if args.command == "validate":
            stats, _, _, _ = inspect_rows(read_rows(shard_paths(args.data), catalog), catalog)
            print(json.dumps(stats, indent=2, ensure_ascii=False))
            return int(bool(stats["candidate_misses"]))
        require(args.threads > 0 and args.batch_size > 0, "thread and batch counts must be positive")
        require(math.isfinite(args.min_logit) and math.isfinite(args.min_margin) and args.min_margin >= 0,
                "logit and margin must be finite, with a nonnegative margin")
        require(args.report_margin is None or math.isfinite(args.report_margin) and args.report_margin >= 0,
                "report margin must be finite and nonnegative")
        if args.command == "train":
            require(args.epochs > 0 and args.first_epoch > 0 and args.negatives > 0 and args.shuffle_buffer > 0 and
                    args.train_probe >= 0 and args.keep_every >= 0 and 128 <= args.max_tokens <= 1024,
                    "invalid training counts or token limit")
            require(args.expected_examples is None or args.expected_examples > 0, "expected example count must be positive")
            require(math.isfinite(args.progress_interval) and args.progress_interval > 0,
                    "progress interval must be positive and finite")
            require(0 <= args.teacher_weight <= 1 and all(math.isfinite(value) and value >= 0
                    for value in (args.encoder_lr, args.head_lr, args.weight_decay)) and args.head_lr > 0,
                    "invalid learning rates, weight decay or teacher weight")
            train(args, catalog)
        else:
            require(getattr(args, "top", 0) >= 0, "--top must be nonnegative")
            run_model(args, catalog)
        return 0
    except (ValueError, KeyError, TypeError, OSError, ImportError) as error:
        print(f"team chat: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    raise SystemExit(cli())
