"""Task-specific observer/lifetime diagnostic freeze; never a new math pass."""
from __future__ import annotations
import argparse
from pathlib import Path
import re
try:
    from . import common as io
    from .qualification_bootstrap import build_lease
except ImportError:
    import common as io
    from qualification_bootstrap import build_lease

def freeze(repo,study,build,destination,cpu_receipt,base_runtime="runtime-v4",scope="coefficient"):
    repo,study,build,destination,cpu_receipt=[Path(p).absolute() for p in (repo,study,build,destination,cpu_receipt)]
    io.require(destination.resolve().is_relative_to(study.resolve()) and destination.resolve()!=study.resolve() and
               (not destination.exists() or not any(destination.iterdir())),"Fresh managed diagnostic child required; never overwrite")
    lease=build_lease(build/".curved-build.lock");io.require(lease,"Wait for coordinated build lock release")
    try:
        io.require(Path(base_runtime).name==base_runtime and scope in ("coefficient","readout-ab"),"Explicit diagnostic base/scope required")
        base_pin=io.identity(study/base_runtime/"runtime-manifest.json");base=io.read(base_pin["path"])
        source_manifest=io.read(study/base_runtime/"source-archive-manifest.json")
        original={row["member"]:row["original"] for row in source_manifest["members"]}
        backend=sorted(set(repo.glob("src/app/typed_gpu*.*"))|set(repo.glob("src/ai/typed*.*")))
        backend_rows=[]
        for path in backend:
            member="repo/"+path.relative_to(repo).as_posix();pin=io.identity(path)
            io.require(pin["sha256"]==original[member]["sha256"],"Backend changed; this diagnostic cannot claim unchanged math scope")
            backend_rows.append({"current":pin,"baseline":original[member],"base_archive_member":member})
        micro=[repo/"tools"/name for name in ("typed_microarena.hpp","typed_microarena.cpp","typed_microarena_tests.cpp")]
        for path in micro:io.verify(original["repo/"+path.relative_to(repo).as_posix()])
        changed=[repo/"tools/typed_growth_lab.cpp",repo/"tools/typed_growth_diagnostics.hpp",repo/"tests/typed_growth_diagnostics_tests.cpp"]
        source_pins=[io.identity(path) for path in micro+changed]
        cpu=io.read(cpu_receipt);io.require(cpu["schema"]=="growth-cpu-diagnostics-test-v1" and cpu["passed"] is True and cpu["exit_code"]==0,
                                        "Actual passed new CPU diagnostics test is required")
        io.verify(cpu["executable"]);io.verify(cpu["log"])
        test=io.identity(build/"curved_typed_growth_diagnostics_tests.exe")
        io.require(test==cpu["executable"] and Path(cpu["command"][0]).resolve()==Path(test["path"]).resolve(),"CPU proof belongs to another test executable")
        marker=re.search(r"typed_growth_diagnostics_checks=(\d+) passed",io.read_bytes(cpu["log"]["path"]).decode("utf-8-sig"))
        io.require(marker and int(marker.group(1))>=39,"New coefficient rejection diagnostics checks did not pass")
        receipt=io.read(build/"last-build.json")
        io.require(receipt["success"] is True and receipt["typed_growth_lab"] is True and receipt["client"] is False and
                   receipt["target"]=="curved_typed_growth_qualification","Fresh successful coordinated diagnostic build required")
        for path in (repo/"cmake/TypedGrowthLab.cmake",repo/"CMakeLists.txt"):
            io.verify(original["repo/"+path.relative_to(repo).as_posix()])
        lab=io.identity(build/"curved_typed_growth_lab.exe");build_pin=io.identity(build/"last-build.json")
        destination.mkdir(parents=True,exist_ok=True)
        def copied(pin,target):
            io.require(not target.exists(),"Diagnostic freeze never overwrites an artifact")
            io.verify(pin);result=io.verified_copy(pin["path"],target)
            io.require(result["sha256"]==pin["sha256"] and result["bytes"]==pin["bytes"],"Diagnostic copy mismatch")
            return result
        frozen_lab=copied(lab,destination/"curved_typed_growth_lab.exe")
        frozen_test=copied(test,destination/"curved_typed_growth_diagnostics_tests.exe")
        dlls={name:copied(pin,destination/name) for name,pin in base["runtime_dlls"].items()}
        sources=[{"original":pin,"frozen":copied(pin,destination/"source"/Path(pin["path"]).relative_to(repo))} for pin in source_pins]
        evidence={"cpu_receipt":copied(io.identity(cpu_receipt),destination/"provenance/cpu-diagnostics.json"),
                  "cpu_log":copied(cpu["log"],destination/"provenance/cpu-diagnostics.log"),
                  "build_receipt":copied(build_pin,destination/"provenance/last-build.json"),
                  "cmake_cache":copied(io.identity(build/"CMakeCache.txt"),destination/"provenance/CMakeCache.txt")}
        for name in ("build.stdout.log","build.stderr.log"):
            path=Path(receipt["logs"])/name
            if path.exists():evidence[name]=copied(io.identity(path),destination/"provenance"/name)
        for pin in source_pins+[lab,test,build_pin,base_pin,*base["runtime_dlls"].values()]+[row["current"] for row in backend_rows]:io.verify(pin)
        manifest={"schema":"typed-growth-coefficient-diagnostic-runtime-v1","created_utc":io.now(),"ready_for_task_diagnostics":True,
            "full_runtime_qualified":False,"positive_learning_passed":False,"training_backend_changed":False,
            "scope":"Registered-C adaptation/pre/post readout A/B snapshots and phase progress only; no numerical/backend change" if scope=="readout-ab" else "Candidate word/matrix rejection observer and completed-session lifetime release; no backend update or comparison sweep",
            "diagnostic_scope":scope,"base_runtime_label":base_runtime,
            "executable":frozen_lab,"cpu_diagnostics_executable":frozen_test,"runtime_dlls":dlls,"cpu_diagnostics_checks_passed":int(marker.group(1)),
            "source_snapshots":sources,"unchanged_backend":backend_rows,"base_runtime_manifest":base_pin,
            "base_source_archive":base["source_archive"],"base_source_archive_manifest":base["source_archive_manifest"],"evidence":evidence,
            "mathematical_scope":f"17backend source/dependency files exactly match qualified {base_runtime}; no new full GPU/numeric qualification claimed",
            "required_next_evidence":["Post-fit FNV matches existing matched128-update result","Nonhead/query/critic SHA256 blocks equal pre/post","Fresh ordered adapt/pre/post native evaluation"] if scope=="readout-ab" else ["Exact failed-job replay diagnostics","Zero-update full native-outcome parity","Measured memory peak after lifetime fix"],
            "old_pilot_stop_and_evidence_untouched":True,"no_model_payload_copied":True,"native_launched":False}
        io.immutable_json(destination/"diagnostic-runtime-manifest.json",manifest)
        print({"ready":True,"output":str(destination),"manifest":io.identity(destination/"diagnostic-runtime-manifest.json"),
               "executable":frozen_lab,"backend_files_unchanged":len(backend_rows),"cpu_checks":int(marker.group(1)),"full_runtime_qualified":False})
    finally:lease[0].CloseHandle(lease[1])

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("repo","study","build","destination","cpu-receipt"):parser.add_argument("--"+name,required=True)
    parser.add_argument("--base-runtime",default="runtime-v4");parser.add_argument("--scope",choices=("coefficient","readout-ab"),default="coefficient")
    args=parser.parse_args();freeze(args.repo,args.study,args.build,args.destination,args.cpu_receipt,args.base_runtime,args.scope)

if __name__=="__main__":main()
