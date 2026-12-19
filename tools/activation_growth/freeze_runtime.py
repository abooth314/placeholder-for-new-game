"""Freeze an already qualified runtime and verify its historical source archive."""
from __future__ import annotations
import argparse
import hashlib
from pathlib import Path
import shutil
import zipfile
try:
    from . import common as io, search, protocol
except ImportError:
    import common as io
    import search, protocol

def archive_member(path, repo, runtime):
    path = Path(path).resolve(strict=True)
    if path.is_relative_to(repo):
        relative = path.relative_to(repo)
        io.require(relative.parts[0] not in ("out", "artifacts") and path.suffix.lower() != ".f32", "No model/output payload in source archive")
        return "repo/" + relative.as_posix()
    io.require(path.is_relative_to(runtime), "Source pin outside repository and protected runtime")
    relative = path.relative_to(runtime)
    io.require(relative.parts[0] == "assets", "Historical runtime archive admits assets only, never state/checkpoints")
    return "frozen-runtime/" + relative.as_posix()

def freeze(repo, qualification, destination, runtime, state_root):
    repo, qualification, destination, runtime, state_root = [Path(p).absolute() for p in (repo, qualification, destination, runtime, state_root)]
    io.require(not destination.exists() or not any(destination.iterdir()), "Preserve nonempty runtime destination; no overwrite")
    io.require(destination.resolve().is_relative_to((repo / "out/activation-growth-study-20261122").resolve()), "Freeze must remain in managed growth study")
    io.require(state_root.resolve().drive.lower() == "c:" and state_root.resolve().is_relative_to(runtime.resolve()), "Use registered protected C state root")
    destination.mkdir(parents=True, exist_ok=True)
    result = io.read(qualification / "qualification-results.json")
    io.require(result["passed"] is True and result["state"] == "complete" and result["training_launched"] is False and
               result["learning_pilot_passed"] is False, "Completed numeric/ABI/teacher-only qualification required")
    execution = io.read(qualification / "execution-pins.json")
    sources = io.read(qualification / "source-asset-pins.json")
    for pin in sources + execution: io.verify(pin)
    io.require(shutil.disk_usage(destination).free >= 256 * 1024**2 + sum(p["bytes"] for p in sources), "Insufficient managed freeze space")
    def copy(pin, path):
        io.require(not path.exists(), f"Preserve existing destination {path}")
        io.verify(pin); copied = io.verified_copy(pin["path"], path)
        io.require(copied["sha256"] == pin["sha256"] and copied["bytes"] == pin["bytes"], "Frozen copy differs from qualification pin")
        return copied
    executables = [pin for pin in execution if Path(pin["path"]).name.startswith("curved_typed_") and Path(pin["path"]).suffix.lower() == ".exe"]
    io.require(len(executables) == 9, "Expected lab plus eight qualified test executables")
    frozen_executables = {Path(pin["path"]).name: copy(pin, destination / Path(pin["path"]).name) for pin in executables}
    dlls = {}
    for name in ("libc++.dll", "libunwind.dll"):
        found = [pin for pin in execution if Path(pin["path"]).name.lower() == name.lower()]
        io.require(found and len({pin["sha256"] for pin in found}) == 1, "Missing/conflicting qualified runtime DLL")
        dlls[name] = copy(found[0], destination / name)
    provenance = destination / "provenance"
    copied_provenance = {}
    for name in ("source-asset-pins.json", "execution-pins.json", "qualification-results.json", "observed-build-receipt.json", "cpu-junit.xml"):
        copied_provenance[name] = copy(io.identity(qualification / name), provenance / name)
    build = io.read(provenance / "observed-build-receipt.json")
    io.require(build["success"] is True and build["typed_growth_lab"] is True and build["client"] is False and
               build["target"] == "curved_typed_growth_qualification", "Qualified headless build recipe differs")
    recipe = {"schema": "typed-growth-build-recipe-v1", "shell": "PowerShell", "working_directory": str(repo),
        "command": ["tools/build.ps1", "-CoreOnly", "-TypedGrowthLab", "-Jobs", "1", "-Target", "curved_typed_growth_qualification",
                    "-BuildDirectory", "out/activation-growth-build-20261122", "-NoInstall"],
        "receipt": copied_provenance["observed-build-receipt.json"], "source_assets": copied_provenance["source-asset-pins.json"],
        "configuration": build["configuration"], "toolchain_pins": [p for p in execution if Path(p["path"]).name in
            ("x86_64-w64-mingw32-clang++.exe", "cmake.exe", "ctest.exe", "CMakeCache.txt")]}
    io.immutable_json(provenance / "build-recipe.json", recipe)
    mapping = [{"original": pin, "member": archive_member(pin["path"], repo.resolve(), runtime.resolve())} for pin in sources]
    io.require(len({row["member"].casefold() for row in mapping}) == len(mapping), "Ambiguous/colliding archive member paths")
    archive = destination / "source-and-assets.zip"
    with zipfile.ZipFile(archive, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True) as output:
        for row in mapping:
            pin = row["original"]; io.verify(pin)
            info = zipfile.ZipInfo(row["member"], date_time=(1980,1,1,0,0,0)); info.compress_type = zipfile.ZIP_DEFLATED
            digest = hashlib.sha256(); size = 0
            with io.retry(lambda: Path(pin["path"]).open("rb")) as source, output.open(info, "w", force_zip64=True) as member:
                for block in iter(lambda: source.read(1024**2), b""):
                    digest.update(block); size += len(block); member.write(block)
            io.require(digest.hexdigest() == pin["sha256"] and size == pin["bytes"], "Source changed while archiving")
    with zipfile.ZipFile(archive, "r") as check:
        io.require(set(check.namelist()) == {r["member"] for r in mapping} and check.testzip() is None, "Archive directory/CRC validation failed")
        for row in mapping:
            digest = hashlib.sha256(); size = 0
            with check.open(row["member"]) as member:
                for block in iter(lambda: member.read(1024**2), b""): digest.update(block); size += len(block)
            io.require(digest.hexdigest() == row["original"]["sha256"] and size == row["original"]["bytes"], "Archived member SHA/length mismatch")
            row["verified_sha256"] = digest.hexdigest(); row["verified_bytes"] = size
            io.require(check.getinfo(row["member"]).extract_version >= 45, "Archive member lacks requested ZIP64 header")
    for pin in sources + execution: io.verify(pin)
    archive_manifest = {"schema": "typed-growth-source-archive-v1", "passed": True, "archive": io.identity(archive),
        "zip64_forced_per_member": True, "members": mapping, "member_count": len(mapping), "uncompressed_bytes": sum(p["bytes"] for p in sources),
        "source_roots": {"repo/": str(repo), "frozen-runtime/": str(runtime)}, "contains_active_models_or_checkpoints": False,
        "asset_role": "Historical reproduction copy only; live assets remain in protected C runtime"}
    io.immutable_json(destination / "source-archive-manifest.json", archive_manifest)
    graphs = {graph: {"id": graph, "recurrent_stages": i, "dense_widths": {layer: search.WIDTHS[layer] for layer in layers},
        "input_complex_columns": 13590, "lstm_width": 384, "clock_parameters": 0, "recurrent_timing": "fixed0.1seconds",
        "matrix_count": 2*i+3, "real_parameters": protocol.PARAMETERS[graph],
        "fixed_dense1_counts": search.DENSE1, "counts_order": list(search.ORDER)} for i,(graph,layers) in enumerate(search.GRAPHS.items(),1)}
    manifest = {"schema": "typed-growth-frozen-runtime-v1", "passed": True, "created_utc": io.now(),
        "executables": frozen_executables, "runtime_dlls": dlls, "qualified_graphs": graphs,
        "source_archive": io.identity(archive), "source_archive_manifest": io.identity(destination / "source-archive-manifest.json"),
        "build_recipe": io.identity(provenance / "build-recipe.json"), "provenance": copied_provenance,
        "qualification_scope": "Numeric/ABI/native-teacher only; no learning-pilot or policy-competence pass",
        "no_active_model_payload_copied": True, "asset_source": str(runtime / "assets")}
    io.immutable_json(destination / "runtime-manifest.json", manifest)
    source_pins = [manifest["source_archive"], manifest["source_archive_manifest"], manifest["build_recipe"],
                   copied_provenance["observed-build-receipt.json"], copied_provenance["qualification-results.json"],
                   io.identity(destination / "runtime-manifest.json"), *dlls.values()]
    source_pins += [p for p in sources if Path(p["path"]).resolve().is_relative_to((runtime / "assets").resolve())]
    config = {"schema": "activation-growth-runtime-config-v1", "executable": frozen_executables["curved_typed_growth_lab.exe"],
        "runtime_dlls": dlls, "runtime_root": str(runtime), "assets": str(runtime / "assets"), "state_root": str(state_root),
        "output_root": str(repo / "out/activation-growth-study-20261122"), "control_root": str(repo / "out/archer-moving-lab-20261121"),
        "workers": 3, "deadline_utc": "2026-11-22T16:08:40Z", "seed": 836031, "maximum_updates_per_job": 256,
        "fit_readouts": True, "readout_max_rows": 640, "source_pins": source_pins, "qualified_graphs": graphs,
        "freeze_manifest": io.identity(destination / "runtime-manifest.json"), "checkpoint_leaf_protocol": "sha256-job-id-first20-v1",
        "maximum_checkpoint_path_characters": 240, "training_authorized_by_this_manifest": False,
        "still_required": ["Exact train/selection/final corpus plan", "Positive-learning qualification/pilot", "Concrete bounded controller schedule"]}
    io.immutable_json(destination / "runtime-config.json", config)
    print({"ready": True, "runtime": str(destination), "archive_members": len(mapping), "executables": len(executables),
           "manifest": io.identity(destination / "runtime-manifest.json"), "config": io.identity(destination / "runtime-config.json")})

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("repo", "qualification", "destination", "runtime", "state-root"): parser.add_argument("--"+name, required=True)
    args = parser.parse_args(); freeze(args.repo, args.qualification, args.destination, args.runtime, args.state_root)

if __name__ == "__main__": main()
