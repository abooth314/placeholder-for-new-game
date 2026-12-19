"""Export separate activation laboratory metrics without an aggregate ranking."""
import argparse
import csv
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("screen", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    screen = json.loads(args.screen.read_text(encoding="utf-8-sig"))
    rows = []
    for entry in screen["results"]:
        result = entry["result"]
        receipt = json.loads(Path(entry["path"]).read_text(encoding="utf-8-sig"))
        row = {"mask": entry["mask"], "activation_subset": result["configuration"]["label"], "class": result["class"],
               "scenario":receipt["dataset"].get("scenario","foundation"),
               "seed": receipt["protocol"]["seed"], "class_seed": receipt["protocol"]["class_seed"],
               "dataset_digest_fnv1a": receipt["dataset"]["digest_fnv1a"], "initial_hash": result["initial_hash"],
               "accepted_updates": result["accepted"], "rejected_updates": result["rejected"],
               "distinct_train_rows_exposed": receipt["training"]["distinct_train_rows_exposed"],
               "supervised_presentations": receipt["training"]["total_supervised_row_presentations"],
               "result_path": entry["path"]}
        for when in ("before", "after"):
            score = result[f"{when}_held_out"]["aggregate"]
            for axis, values in score["control_heads"].items():
                for metric in ("physical_rmse", "physical_bias", "direction_accuracy", "active_target_rows"):
                    row[f"{when}_{axis}_{metric}"] = values[metric]
            for metric in ("focus_accuracy", "goal_accuracy", "request_positives", "request_eligible", "request_brier"):
                row[f"{when}_{metric}"] = score[metric]
            row[f"{when}_request_precision"] = score["requests"]["precision"]
            row[f"{when}_request_recall"] = score["requests"]["recall"]
        if "capability_probes" in result:
            probes = result["capability_probes"]
            row["metric_protocol"] = probes["protocol_id"]
            row["probe_train_examples"] = probes["train_count"]
            row["probe_held_out_examples"] = probes["held_out_count"]
            for layer, decoder in probes["phase_pitch"]["decoders"].items():
                row[f"phase_{layer}_held_out_rmse_rad"] = decoder["held_out_circular_rmse_radians"]
                row[f"phase_{layer}_low_decoded_magnitude_count"] = decoder["decoded_direction"]["low_magnitude_count"]
            for layer, decoder in probes["factorized_health_pool"]["decoders"].items():
                for axis, name in enumerate(("capacity_radius", "fullness")):
                    row[f"{name}_{layer}_held_out_rmse"] = decoder["axes"][axis]["held_out"]["rmse"]
                    row[f"{name}_{layer}_held_out_r2"] = decoder["axes"][axis]["held_out"]["r2"]
            for layer, decoder in probes["signed_grounded_flag"]["decoders"].items():
                row[f"signed_flag_{layer}_held_out_accuracy"] = decoder["axes"][0]["held_out"]["sign_accuracy"]
            last_layer="lstm_hidden" if receipt["protocol"].get("direct_lstm_output") else "dense2"
            for delay in probes["temporal_phase_recall"]:
                suffix=f"delay_{delay['neutral_decisions']}_{last_layer}_rmse_rad"
                row[f"memory_{suffix}"] = delay["decoders"][last_layer]["held_out_circular_rmse_radians"]
                row[f"memory_reset_control_{suffix}"] = delay["reset_state_no_memory_control"][last_layer]["held_out_circular_rmse_radians"]
                row[f"memory_shuffled_control_{suffix}"] = delay["shuffled_cue_history_control"][last_layer]["held_out_circular_rmse_radians"]
        if "native_frozen" in result:
            native = result["native_frozen"]
            row["native_seed_count"] = native["evaluation_seed_count"]
            for metric in ("rounds", "rounds_with_hit", "attempts", "hits", "resolved_projectiles", "projectile_hits", "heals", "effective_healing"):
                row[f"native_{metric}"] = native["totals"][metric]
        rows.append(row)
    fields = list(dict.fromkeys(key for row in rows for key in row))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    print(f"Exported {len(rows)} configurations; blank cells mean unmeasured or undefined")


if __name__ == "__main__":
    main()
