"""Freeze the qualified Session test overlay; no growth runtime qualification."""
from __future__ import annotations
import argparse
import copy
import hashlib
from pathlib import Path
import struct
import zipfile
try:
    from . import common as io
    from .qualification_bootstrap import summary_from_log
except ImportError:
    import common as io
    from qualification_bootstrap import summary_from_log

EXCLUDED_EXECUTION = ("learner_initialization_seconds", "world_setup_seconds", "rollout_and_boundary_seconds",
                      "session_episode_index", "learner_reused")

def metric_snapshot(value):
    value = copy.deepcopy(value); value.pop("episode")
    for key in EXCLUDED_EXECUTION: value["execution"].pop(key)
    return value

def frame_identity(path, row):
    raw = io.read_bytes(path)
    magic, version, schema, header_bytes, frame_bytes, count, index, expected = struct.unpack_from("<8s6IQ", raw)
    io.require(magic == b"TMREF01\0" and version == 1 and header_bytes == 40 and count == row["frames"] and
               index == row["index"] and frame_bytes > 0 and len(raw) == header_bytes + count * frame_bytes,
               "Diagnostic frame header/ABI/count differs")
    value = 14695981039346656037
    for byte in memoryview(raw)[header_bytes:]: value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    io.require(value == expected and str(value) == row["frames_fnv1a64_decimal"], "Reference frame payload FNV differs")
    return {"file": io.identity(path), "magic": "TMREF01", "version": version, "typed_schema": schema,
            "header_bytes": header_bytes, "frame_bytes": frame_bytes, "frames": count, "case_index": index,
            "payload_fnv1a64_decimal": str(value), "training_corpus": False}

def freeze(repo, study, evidence, destination):
    repo, study, evidence, destination = [Path(p).absolute() for p in (repo, study, evidence, destination)]
    io.require(destination.resolve().is_relative_to(study.resolve()) and destination.resolve() != study.resolve(), "Overlay must stay in managed study")
    io.require(not destination.exists() or not any(destination.iterdir()), "Preserve nonempty overlay destination")
    destination.mkdir(parents=True, exist_ok=True)
    base_manifest = study / "runtime-v1/runtime-manifest.json"; base_pin = io.identity(base_manifest); base = io.read(base_manifest)
    io.require(base["passed"] and base["no_active_model_payload_copied"], "Qualified frozen base required")
    proof = io.read(evidence / "parity-results.json"); reference = io.read(evidence / "reference/reference.json")
    io.require(proof["schema"] == "typed-microarena-session-parity-v1" and proof["passed"] is True and
               proof["GPU_used"] is False and proof["accepted_training_updates"] == 0 and len(proof["cases"]) == 4,
               "Completed four-case CPU parity proof required")
    io.require(reference["schema"] == "typed-microarena-parity-reference-v1" and reference["passed"] is True and
               reference["training_corpus"] is False and len(reference["cases"]) == 4, "Diagnostic reference manifest differs")
    io.require(summary_from_log(evidence / "parity.log", proof["schema"]) == proof and
               summary_from_log(evidence / "reference.log", reference["schema"]) == reference,
               "Published parity/reference JSON differs from original log JSON")
    cases = []; frames = []
    for index,(row,ref) in enumerate(zip(proof["cases"], reference["cases"])):
        io.require(row["passed"] is True and ref["index"] == index and row["frames_compared"] == ref["frames"] and
                   all(row[k] == ref[k] for k in ("scenario", "seed", "role_index", "synthetic_state_reset_control")), "Parity/reference case identity differs")
        fresh, reused = row["fresh_metrics"], row["reused_metrics"]
        io.require(fresh == ref["metrics"] and metric_snapshot(fresh) == metric_snapshot(reused), "Original native metric equality failed")
        for metrics in (fresh,reused):
            io.require(metrics["initial_incoming_memory_max_abs"] == 0 and metrics["recurrent_continuity_max_error"] == 0 and
                       metrics["accepted_training_updates"] == 0 and metrics["rejected_training_updates"] == 0 and
                       metrics["missed_native_decisions"] == 0 and metrics["execution"]["learner_settled_at_boundary"] is True and
                       metrics["execution"]["pending_bridge_inference_at_boundary"] is False and metrics["physical"]["pilot_world_epoch"] == index+1,
                       "Session reset/update/continuity/world-epoch invariant failed")
        if row["synthetic_state_reset_control"]:
            io.require(fresh["outgoing_memory_max_abs"] > 0 and reused["outgoing_memory_max_abs"] > 0, "Nonzero memory control was not exercised")
        path = evidence / "reference" / ref["filename"]; frame = frame_identity(path,ref); frames.append(frame)
        cases.append({"index": index, "scenario": row["scenario"], "seed": row["seed"], "role_index": row["role_index"],
            "frames_compared": row["frames_compared"], "encoded_input_fnv1a64_decimal": row["encoded_input_fnv1a64_decimal"],
            "behavior_fields_fnv1a64_decimal": row["behavior_fields_fnv1a64_decimal"], "synthetic_state_reset_control": row["synthetic_state_reset_control"],
            "fresh_execution": fresh["execution"], "reused_execution": reused["execution"], "diagnostic_frame": frame})
    io.require(sum(c["frames_compared"] for c in cases) == 640 and len({(f["typed_schema"],f["frame_bytes"]) for f in frames}) == 1,
               "Declared640-frame comparison/consistent ABI missing")
    sources = [io.identity(repo / "tools" / name) for name in ("typed_microarena.hpp", "typed_microarena.cpp", "typed_microarena_tests.cpp")]
    executable = io.identity(repo / "out/activation-growth-build-20261122/curved_typed_microarena_tests.exe")
    inputs = sources + [executable]
    def copied(pin, destination_path):
        io.require(not destination_path.exists(), "Overlay never overwrites a destination")
        io.verify(pin); result = io.verified_copy(pin["path"],destination_path)
        io.require(result["sha256"] == pin["sha256"] and result["bytes"] == pin["bytes"], "Overlay copy differs")
        return result
    frozen_exe = copied(executable,destination / "curved_typed_microarena_tests.exe")
    dlls = {name: copied(pin,destination / name) for name,pin in base["runtime_dlls"].items()}
    metadata = {}
    for name in ("reference.log", "parity.log", "parity-results.json", "reference/reference.json"):
        pin = io.identity(evidence / name); inputs.append(pin); metadata[name] = copied(pin,destination / "provenance" / name)
    # The base holds the immutable mathematical/asset provenance; do not attach
    # an uncompiled growth_lab.cpp snapshot to this microarena-only test proof.
    input_map = [{"original": p, "member": "repo/tools/" + Path(p["path"]).name} for p in sources]
    input_map += [{"original": f["file"], "member": "diagnostics/reference/" + Path(f["file"]["path"]).name} for f in frames]
    inputs += [f["file"] for f in frames]
    source_archive = destination / "microarena-sources-and-diagnostic-frames.zip"
    with zipfile.ZipFile(source_archive,"x",compression=zipfile.ZIP_DEFLATED,compresslevel=6,allowZip64=True) as archive:
        for row in input_map:
            pin = row["original"]; io.verify(pin)
            info = zipfile.ZipInfo(row["member"], date_time=(1980,1,1,0,0,0)); info.compress_type = zipfile.ZIP_DEFLATED
            digest = hashlib.sha256(); size = 0
            with Path(pin["path"]).open("rb") as source, archive.open(info,"w",force_zip64=True) as member:
                for block in iter(lambda: source.read(1024**2),b""): member.write(block); digest.update(block); size += len(block)
            io.require(digest.hexdigest() == pin["sha256"] and size == pin["bytes"], "Input changed while overlay archive was written")
    with zipfile.ZipFile(source_archive,"r") as archive:
        io.require(archive.testzip() is None and set(archive.namelist()) == {r["member"] for r in input_map}, "Overlay ZIP directory/CRC failed")
        for row in input_map:
            data = archive.read(row["member"])
            io.require(len(data) == row["original"]["bytes"] and hashlib.sha256(data).hexdigest() == row["original"]["sha256"], "Overlay archive member SHA failed")
    for pin in inputs + [base_pin, *base["runtime_dlls"].values()]: io.verify(pin)
    manifest = {"schema": "typed-microarena-session-test-overlay-v1", "passed": True, "created_utc": io.now(),
        "base_runtime_manifest": base_pin, "qualified_test_executable": frozen_exe, "original_test_executable": executable,
        "runtime_dlls": dlls, "source_pins": sources, "archive": io.identity(source_archive), "archive_members": input_map,
        "evidence": metadata, "cases": cases, "frames_compared": 640, "GPU_used": False,
        "accepted_training_updates": 0, "native_metrics_independently_revalidated": True,
        "compiled_scope": "Qualified microarena test executable and its three microarena sources only",
        "full_growth_runtime_ready": False, "growth_lab_source_or_executable_included": False,
        "raw_diagnostic_files_retained_in_place": True, "training_corpus": False,
        "limits": proof["limits"], "no_new_native_runs": True}
    io.immutable_json(destination / "overlay-manifest.json",manifest)
    print({"ready": True,"overlay": str(destination),"manifest": io.identity(destination / "overlay-manifest.json"),
           "archive_bytes": manifest["archive"]["bytes"],"frames": 640,"full_growth_runtime_ready": False})

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("repo","study","evidence","destination"): parser.add_argument("--"+name,required=True)
    args=parser.parse_args(); freeze(args.repo,args.study,args.evidence,args.destination)

if __name__ == "__main__": main()
