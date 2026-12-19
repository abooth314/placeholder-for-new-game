"""An encoder scores each context and candidate interpretation together."""

from collections import Counter, defaultdict
from itertools import islice
import json
import math
from pathlib import Path
import random

import torch
from torch import nn
from transformers import AutoConfig, AutoModel, AutoTokenizer

from data import FALLBACKS, build_candidates, canonical, clauses, context_text, describe, proposal_output


MODEL_FORMAT = 1


class Ranker(nn.Module):
    def __init__(self, base, max_tokens, pretrained=True):
        super().__init__()
        config = AutoConfig.from_pretrained(base, local_files_only=True)
        self.encoder = (AutoModel.from_pretrained(base, config=config, local_files_only=True, attn_implementation="sdpa")
                        if pretrained else AutoModel.from_config(config, attn_implementation="sdpa"))
        self.tokenizer = AutoTokenizer.from_pretrained(base, local_files_only=True)
        self.max_tokens = max_tokens
        self.score = nn.Sequential(nn.LayerNorm(config.hidden_size), nn.Linear(config.hidden_size, 128),
                                   nn.GELU(), nn.Dropout(0.1), nn.Linear(128, 1))

    def forward(self, context, hypotheses, device):
        inputs = self.tokenizer(context, hypotheses, padding=True, truncation="only_first",
                                max_length=self.max_tokens, return_tensors="pt").to(device)
        states = self.encoder(**inputs).last_hidden_state
        mask = inputs["attention_mask"].unsqueeze(-1)
        pooled = (states * mask).sum(dim=1) / mask.sum(dim=1)
        return self.score(pooled).squeeze(-1)


def choose_device(requested, threads):
    torch.set_num_threads(threads)
    torch.set_float32_matmul_precision("high")
    if requested == "auto":
        requested = "cuda" if torch.cuda.is_available() else "cpu"
    if requested == "cuda" and not torch.cuda.is_available():
        raise ValueError("CUDA is unavailable. Use --device cpu or install the CUDA build.")
    return torch.device(requested)


def clause_candidates(row, catalog):
    for start, end in clauses(row["message"]["text"]):
        proposals, truncated = build_candidates(row, catalog, start, end)
        yield start, end, proposals, truncated


def training_pairs(rows, catalog, negatives, teacher_weight, rng, on_row=None):
    for row in rows:
        teacher = {(item["clause"], canonical(item["proposal"])): item["probability"]
                   for item in row.get("teacher", [])}
        for index, (start, end, proposals, _) in enumerate(clause_candidates(row, catalog)):
            gold = row["answers"][index]
            if gold is None:
                continue
            gold_key = canonical(gold)
            proposals = {canonical(proposal): proposal for proposal in proposals}
            if gold_key not in proposals:
                raise ValueError(f"{row['id']}: gold interpretation missing from candidates")
            negative_keys = [key for key in proposals if key != gold_key]
            selected = [key for key in negative_keys if (index, key) in teacher]
            sampled = [key for key in negative_keys if key not in selected]
            rng.shuffle(sampled)
            same_kind = [key for key in sampled if proposals[key]["kind"] == gold["kind"]]
            fallback = [key for key in sampled if proposals[key]["kind"] in FALLBACKS]
            selected = list(dict.fromkeys(selected + fallback + same_kind[:max(1, negatives // 2)] + sampled))
            # All explicitly scored teacher candidates survive negative sampling.
            selected = selected[:max(negatives, sum((index, key) in teacher for key in negative_keys))]
            context = context_text(row, catalog, start, end)
            items = []
            for key in [gold_key, *selected]:
                hard = float(key == gold_key)
                soft = teacher.get((index, key))
                target = hard if soft is None else hard * (1 - teacher_weight) + soft * teacher_weight
                items.append((context, describe(row, proposals[key], catalog), target))
            rng.shuffle(items)
            yield from items
        if on_row is not None:
            on_row()


class CandidateLoss(torch.autograd.Function):
    """Mean binary cross-entropy for independent hard or soft candidate scores."""

    @staticmethod
    def forward(ctx, logits, targets):
        # Only these scalars need the precision of the original teacher scores.
        # The encoder and scoring head retain their usual mixed precision.
        z, p = logits.double(), targets.double()
        loss = torch.where(z >= 0, (1 - p) * z, -p * z) + torch.log1p(torch.exp(-z.abs()))
        # Factor sigmoid(z) - p using the log-odds difference. Choose the
        # branch with a nonpositive exponent so even large errors stay finite.
        # Hard targets have infinite log-odds and an exact factor of one.
        delta = z - (torch.log(p) - torch.log1p(-p))
        scale = torch.where(delta >= 0, (1 - p) * torch.sigmoid(z), -p * torch.sigmoid(-z))
        gradient = scale * -torch.expm1(-delta.abs())
        ctx.save_for_backward(gradient)
        return loss.mean()

    @staticmethod
    @torch.autograd.function.once_differentiable
    def backward(ctx, upstream):
        gradient, = ctx.saved_tensors
        return gradient * (upstream / gradient.numel()), None


def train_epoch(model, optimizer, pairs, batch_size, device, bf16=False, on_batch=None):
    model.train()
    loss_total = 0.
    count = 0
    pairs = iter(pairs)
    while batch := list(islice(pairs, batch_size)):
        context, hypotheses, values = zip(*batch)
        targets = torch.tensor(values, dtype=torch.float64, device=device)
        optimizer.zero_grad(set_to_none=True)
        with torch.autocast(device_type=device.type, dtype=torch.bfloat16, enabled=bf16):
            logits = model(list(context), list(hypotheses), device)
        loss = CandidateLoss.apply(logits.float(), targets)
        loss.backward()
        nn.utils.clip_grad_norm_(model.parameters(), 1.0, error_if_nonfinite=True)
        optimizer.step()
        loss_total += loss.detach().item() * len(batch)
        count += len(batch)
        if on_batch is not None:
            on_batch(count, loss_total / count)
    if not count:
        raise ValueError("training split produced no pairs")
    return {"pairs": count, "pair_loss": loss_total / count}


def select_proposal(proposals, scores, min_logit, min_margin):
    if not all(math.isfinite(score) for score in scores):
        raise ValueError("model returned a nonfinite ranking score")
    order = sorted(range(len(scores)), key=lambda index: (-scores[index], index))
    winner = order[0]
    if scores[winner] < min_logit or scores[winner] - scores[order[1]] < min_margin:
        return {"kind": "inconclusive"}, order, "score_or_margin"
    return proposals[winner], order, None


def select_report_target(proposals, scores, selected, order, min_margin):
    """A competitive target for the same correction is enough to defer it."""
    if "report" not in selected:
        return selected, None
    for index in order[1:]:
        rival = proposals[index]
        if rival["kind"] == selected["kind"] and rival.get("report") != selected["report"]:
            if scores[order[0]] - scores[index] < min_margin:
                return {"kind": "inconclusive"}, "report_target_margin"
            break
    return selected, None


@torch.inference_mode()
def predict_rows(model, rows, catalog, batch_size, device, min_logit, min_margin, report_margin=None):
    model.eval()
    rows = iter(rows)
    # Batch across snapshots so short chat lines can share a forward pass.
    for block in iter(lambda: list(islice(rows, 16)), []):
        jobs = []
        contexts = []
        hypotheses = []
        for row in block:
            for start, end, proposals, truncated in clause_candidates(row, catalog):
                context = context_text(row, catalog, start, end)
                jobs.append((start, end, proposals, truncated, len(contexts)))
                contexts.extend([context] * len(proposals))
                hypotheses.extend(describe(row, proposal, catalog) for proposal in proposals)
        scores = []
        for first in range(0, len(contexts), batch_size):
            last = first + batch_size
            scores.extend(model(contexts[first:last], hypotheses[first:last], device).cpu().tolist())
        index = 0
        for row in block:
            clauses_for_row = []
            for _ in clauses(row["message"]["text"]):
                start, end, proposals, truncated, offset = jobs[index]
                logits = scores[offset:offset + len(proposals)]
                selected, order, reason = select_proposal(proposals, logits, min_logit, min_margin)
                if report_margin is not None:
                    selected, target_reason = select_report_target(proposals, logits, selected, order, report_margin)
                    reason = reason or target_reason
                clauses_for_row.append((start, end, proposals, truncated, selected, order, reason, logits))
                index += 1
            yield row, clauses_for_row


def envelope(row, results, catalog, model_id, top):
    output = {"schema_version": 1, "message_id": row["message"]["id"], "context_snapshot_id": row["id"],
              "catalog_version": catalog.revision, "model_id": model_id, "clauses": []}
    for index, (start, end, proposals, truncated, selected, order, reason, scores) in enumerate(results):
        chosen = proposal_output(row, selected, catalog, start, end)
        kind = chosen["kind"]
        status = {"no_action": "no_action", "inconclusive": "inconclusive"}.get(kind, "resolved")
        record = {"status": status, "evidence": chosen["evidence"]["clause"], "candidate_count": len(proposals),
                  "candidate_truncation": truncated}
        if status == "resolved":
            chosen["proposal_id"] = f"{row['id']}:{index}"
            record["proposal"] = chosen
        if reason:
            record["reason"] = reason
        if top:
            record["alternatives"] = [
                {"proposal": proposal_output(row, proposals[candidate], catalog, start, end),
                 "rank_logit": round(scores[candidate], 5)} for candidate in order[:top]
            ]
        output["clauses"].append(record)
    return output


def error_flags(answer, selected, proposals):
    expected, actual = answer["kind"], selected["kind"]
    flags = Counter(clauses=1, exact=int(answer == selected), candidate_recall=int(answer in proposals),
                    actionable=int(expected not in FALLBACKS), no_action=int(expected == "no_action"),
                    inconclusive=int(expected == "inconclusive"), predicted_inconclusive=int(actual == "inconclusive"))
    if actual not in FALLBACKS and expected in FALLBACKS:
        flags["false_action"] += 1
    if actual in FALLBACKS and expected not in FALLBACKS:
        flags["missed_callout"] += 1
    if actual == "report.retract" and (expected != actual or selected["report"] != answer["report"]):
        flags["false_cancellation"] += 1
    if expected == actual:
        answer_sites = [answer.get(field) for field in ("site", "from_site", "instead_of")]
        result_sites = [selected.get(field) for field in ("site", "from_site", "instead_of")]
        answer_sites += [item["value"] for item in answer.get("changes", []) if item["field"] == "site"]
        result_sites += [item["value"] for item in selected.get("changes", []) if item["field"] == "site"]
        if answer_sites != result_sites:
            flags["wrong_site"] += 1
        if answer.get("report") != selected.get("report"):
            flags["wrong_report"] += 1
    return flags


def evaluate(predictions, misses=None):
    totals, kinds, maps, tags = Counter(), defaultdict(Counter), defaultdict(Counter), defaultdict(Counter)
    for row, results in predictions:
        for index, (start, end, proposals, truncated, selected, order, _, scores) in enumerate(results):
            answer = row["answers"][index]
            if answer is None:
                continue
            flags = error_flags(answer, selected, proposals)
            flags["truncated"] += int(truncated)
            totals.update(flags)
            kinds[answer["kind"]].update(flags)
            maps[row["map"]].update(flags)
            for tag in row.get("tags", []):
                tags[tag].update(flags)
            if misses is not None and not flags["exact"]:
                misses.write(json.dumps({"id": row["id"], "map": row["map"], "tags": row.get("tags", []),
                                         "text": row["message"]["text"][start:end], "expected": answer,
                                         "selected": selected, "top": proposals[order[0]],
                                         "top_rank_logit": scores[order[0]]}, ensure_ascii=False) + "\n")
    if not totals["clauses"]:
        raise ValueError("evaluation split is empty")
    return {"totals": dict(totals), "exact_rate": totals["exact"] / totals["clauses"],
            "by_kind": dict(kinds), "by_map": dict(maps), "by_tag": dict(tags)}


def new_optimizer(model, encoder_lr, head_lr, weight_decay):
    if encoder_lr:
        return torch.optim.AdamW([{"params": model.encoder.parameters(), "lr": encoder_lr},
                                  {"params": model.score.parameters(), "lr": head_lr}], weight_decay=weight_decay)
    model.encoder.requires_grad_(False)
    return torch.optim.AdamW(model.score.parameters(), lr=head_lr, weight_decay=weight_decay)


def save_checkpoint(path, model, metadata):
    path = Path(path)
    partial = path.with_suffix(".tmp")
    record = {"format": MODEL_FORMAT, "model": model.state_dict(), "metadata": metadata}
    try:
        torch.save(record, partial)
        if path.name.startswith("epoch-"):
            partial.rename(path)
        else:
            partial.replace(path)
    finally:
        partial.unlink(missing_ok=True)


def read_checkpoint(path):
    checkpoint = torch.load(path, map_location="cpu", weights_only=True)
    if checkpoint["format"] != MODEL_FORMAT:
        raise ValueError("unsupported model checkpoint")
    return checkpoint


def load_checkpoint(base, checkpoint, device):
    model = Ranker(base, checkpoint["metadata"]["max_tokens"], pretrained=False)
    model.load_state_dict(checkpoint["model"], strict=True)
    return model.to(device)


def seed_training(seed):
    torch.manual_seed(seed)
    return random.Random(seed)
