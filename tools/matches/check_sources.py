"""Inexpensive matches-lane checks; this does not compile or run native code."""
from pathlib import Path
import ast
import json
import re

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "out/content-migration-20261118/matches"

def unique(pairs):
    result = {}
    for key, value in pairs:
        assert key not in result, f"duplicate JSON key: {key}"
        result[key] = value
    return result

def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique)

def cpp_delimiters(path):
    text = path.read_text(encoding="utf-8-sig")
    # Comments, normal strings/chars and C++ raw strings contribute no delimiters.
    tokens = re.compile(r'R"([^\s()\\]{0,16})\(.*?\)\1"|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)
    code = tokens.sub(lambda match: "\n" * match.group().count("\n"), text)
    stack = []
    for index, char in enumerate(code):
        if char in "([{": stack.append((char,index))
        elif char in ")]}":
            assert stack and stack[-1][0] == {')':'(',']':'[','}':'{'}[char], f"delimiter mismatch in {path}"
            stack.pop()
    assert not stack, f"unclosed delimiter in {path}: {stack[-1]}"

def main():
    roots = {
        "coppermere": "src/modes/coppermere/content", "tideglass":"src/modes/tideglass/content",
        "gulch":"assets/gulch", "stormglass":"src/modes/stormglass/content",
        "kilnwater":"src/modes/kilnwater/content", "cinderlock":"src/modes/cinderlock/content",
        "valley":"assets/valley", "saltwake":"src/modes/saltwake/content", "arena":"assets/arena",
        "relay":"tests/fixtures/content-matches/beacon",
        "relay_rules":"tests/fixtures/content-matches/same-field",
        "policy_variants":"tests/fixtures/content-matches/family-policies",
    }
    rules = {}
    records = []
    for pack, relative in roots.items():
        root = ROOT / relative
        manifest = read(root / "pack.json")
        module = read(root / "modules/matches.json")
        assert module["schema"] == 1
        assert 0 < len(module["definitions"]) <= 32
        for definition in module["definitions"]:
            id = definition["id"]
            assert id not in rules
            rules[id] = definition
            if "script" in definition:
                script = (root / definition["script"]).resolve()
                assert script.is_relative_to(root.resolve()) and script.stat().st_size <= 65536
            if "control" in definition:
                control = definition["control"]
                assert len(control["income"]) == control["sites"] + 1
                assert control["income"][0] == 0
            for pickup in definition.get("pickups", []):
                if "period_ticks" in pickup:
                    assert 0 < pickup["first_ticks"] <= pickup["duration_ticks"]
        for session in manifest.get("sessions", []):
            if "rules" in session: assert session["rules"] in {d["id"] for d in module["definitions"]}
        records.append({"pack":pack,"definitions":len(module["definitions"]),"path":relative})
    copper, tide = rules["coppermere:field"]["control"], rules["tideglass:reach"]["control"]
    assert copper["cap"] == 2000 and tide["cap"] == 1500
    assert copper["award_order"] == "income_then_capture" and tide["award_order"] == "capture_then_income"
    assert copper["intervals"] == [0,360,270,180,90,30] and tide["income"] == [0,2,5,30]
    assert sum(len(d.get("pickups",[])) for d in rules.values()) == 19
    paths = [
        *ROOT.glob("src/content/match*.hpp"), *ROOT.glob("src/content/match*.cpp"),
        *ROOT.glob("src/modes/match*.hpp"), *ROOT.glob("src/modes/match*.cpp"),
        *ROOT.glob("src/modes/pack_match.*"), *ROOT.glob("src/ui/match_hud.*"),
        ROOT / "src/app/main.cpp", ROOT / "src/app/arena_mode_library.cpp", ROOT / "src/app/arena_mode_library.hpp",
    ]
    for mode in roots.keys() - {"arena","relay","relay_rules","policy_variants"}:
        paths += list((ROOT / "src/modes" / mode).glob("match.*"))
        paths += list((ROOT / "src/modes" / mode).glob("rules.*"))
        paths += [ROOT / f"src/modes/{mode}/client.cpp", ROOT / f"src/modes/{mode}/hud.cpp"]
        client = (ROOT / f"src/modes/{mode}/client.cpp").read_text(encoding="utf-8-sig")
        assert "const Battlefield field(catalog" in client
        start = client.index("bool play_from_title(")
        entry = client[start:client.index("\n}",start)]
        assert "load_catalog" in entry
        assert not re.search(r'load_catalog\([^,]+,\s*\{\}',entry), f"empty user path in {mode} title launch"
        assert "select_match_rules(catalog, rules_id," in entry, f"selected binding not passed in {mode}"
        header = (ROOT / f"src/modes/{mode}/client.hpp").read_text(encoding="utf-8-sig")
        assert "const std::string &rules_id = {}" in header
    paths += [ROOT / "src/modes/cinderlock/objectives.cpp", ROOT / "src/modes/cinderlock/presentation.cpp",
              ROOT / "src/modes/stormglass/bots.cpp", ROOT / "src/modes/saltwake/bots.cpp",
              ROOT / "src/modes/control_program.hpp", ROOT / "src/modes/control_program.cpp",
              ROOT / "src/modes/policy_bridge.hpp", ROOT / "src/modes/policy_bridge.cpp",
              ROOT / "src/modes/family_policy_tests.cpp"]
    for mode in ("gulch", "stormglass", "kilnwater", "cinderlock", "valley", "saltwake"):
        assert rules[next(id for id in rules if id.startswith(mode+":"))]["script"] == "matches/rules.lua"
        assert "policy_variants:"+mode in rules
        source = (ROOT / f"src/modes/{mode}/match.cpp").read_text(encoding="utf-8-sig")
        assert "policy_.bind(" in source and "policy_.plan(" in source and "policy_.pump(" in source
        assert "policy_error()" in (ROOT / f"src/modes/{mode}/match.hpp").read_text(encoding="utf-8-sig")
    assert "This physical adapter exposes authored tuning" not in (ROOT / "src/content/matches_content.cpp").read_text(encoding="utf-8-sig")
    for path in sorted(set(paths)): cpp_delimiters(path)
    for path in (ROOT / "tools/matches").glob("*.py"): ast.parse(path.read_text(encoding="utf-8"))
    main = (ROOT / "src/app/main.cpp").read_text(encoding="utf-8-sig")
    assert "--pack-match-diagnostic" in main and "pack-match-entry.json" in main
    assert "Same-field rule cases did not preserve geometry" in main
    assert rules["relay_rules:one"]["control"]["cap"] == 3 and rules["relay_rules:two"]["control"]["cap"] == 7
    assert "discover_pack_sessions(assets, user, bundled_packs)" in (ROOT / "src/content/catalog.cpp").read_text(encoding="utf-8-sig")
    cmake = (ROOT / "cmake/content-matches.cmake").read_text(encoding="utf-8")
    for path in re.findall(r'src/[^\s)]+\.(?:cpp|hpp)',cmake): assert (ROOT / path).is_file(), path
    OUT.mkdir(parents=True,exist_ok=True)
    result = {"state":"passed","scope":"JSON/source/interface checks only; no compiler or native execution",
              "packs":records,"definitions":len(rules),"cpp_files_checked":len(set(paths)),
              "resource_orders":"opposite explicit orders and original tables",
              "pickup_definitions":19,"all_eight_title_paths":"selected user root and prepared landscape passed",
              "six_family_policies":"bound shipped Lua and six alternate selected IDs; native execution pending qualification"}
    (OUT / "cheap-checks.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(f"Passed matches source checks: {len(rules)} definitions, {len(set(paths))} C++ files, 19 pickup recipes.")

if __name__ == "__main__": main()
