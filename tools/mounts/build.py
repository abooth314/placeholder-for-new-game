"""Validate and assemble the isolated, offline mount workshop and synthesized sounds."""
import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "tools" / "mounts"
ASSETS = ROOT / "assets" / "mounts"
EXPECTED_THREE = "7b1c5d75b28d9de15042e2b374f83566d8c7146697af8fdeb4558b0fb528a585"
EXPECTED_ARCHIVE = "9282f12c4fd79ea7d35325ca2a3c86451bbb5c0c64a7120dbd4707617c004fcd"
CLASSES = {"Swordsman", "Archer", "Cleric", "Arcanist", "Oathkeeper", "Infiltrator"}


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate(designs, motion, sounds, actors):
    require(all(x.get("schema") == 1 for x in (designs, motion, sounds)), "Expected schema 1")
    mounts = designs["mounts"]
    require(len(mounts) >= 8, "The collection needs at least eight designs")
    ids = [d["id"] for d in mounts]
    require(len(ids) == len(set(ids)), "Duplicate mount ID")
    require(CLASSES <= {d["affinity"] for d in mounts}, "A playable class lacks an affinity")
    require(len({d["family"] for d in mounts}) >= 6, "Mount silhouettes need distinct families")
    cue_ids = {c["id"] for c in sounds["cues"]}
    require(len(cue_ids) == len(sounds["cues"]), "Duplicate sound cue ID")
    for d in mounts:
        require(re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", d["id"]), "Bad mount ID")
        require(len(d["body"]) == 3 and all(0.2 < v < 2 for v in d["body"]), "Invalid body radii")
        require(1.3 < d["seat_y"] < 2.2 and d["seat_y"] > d["body_y"], "Invalid saddle height")
        require(all(re.fullmatch(r"#[0-9a-fA-F]{6}", c) for c in d["colors"].values()), "Invalid color")
        require(set(d["sounds"]) == {"step", "voice", "tack"} and set(d["sounds"].values()) <= cue_ids, "Missing mount sound")
        require(.1 < d["gait"]["stride"] < .9 and .1 < d["gait"]["lift"] < .5 and .5 < d["gait"]["cycle"] < 2, "Invalid gait")
    for name in ("mount", "dismount"):
        clip = motion[name]
        require(.5 < clip["seconds"] < 5, f"{name} duration")
        keys = clip["keys"]
        require(keys[0]["t"] == 0 and keys[-1]["t"] == 1, f"{name} must cover the timeline")
        require(all(a["t"] < b["t"] for a, b in zip(keys, keys[1:])), f"{name} times must increase")
        for key in keys:
            require(all(len(key[n]) == 3 and all(math.isfinite(v) for v in key[n]) for n in ("hip", "left", "right")), f"{name} pose invalid")
            require(0 <= key["reach"] <= 1 and abs(key["lean"]) < .5, f"{name} upper body invalid")
            require(key["left"][1] >= 0 and key["right"][1] >= 0, f"{name} foot below ground")
    for a, b in ((motion["mount"]["keys"][-1], motion["dismount"]["keys"][0]),
                 (motion["mount"]["keys"][0], motion["dismount"]["keys"][-1])):
        require(all(a[k] == b[k] for k in ("hip", "left", "right", "reach", "lean")), "Mount/dismount endpoints disagree")
    gait = motion["locomotion"]
    require(.4 < gait["stance_fraction"] < .8 and len(set(gait["leg_phase"].values())) == 4, "Invalid footfall phases")
    actor_ids = {x["id"] for x in actors["visuals"]}
    require({f"core:{n.lower()}_pose" for n in CLASSES} <= actor_ids, "Missing class art")
    vendor = SOURCE / "vendor" / "three.min.js"
    require(sha256(vendor) == EXPECTED_THREE, "Pinned Three.js file has changed")
    archive = ROOT / ".dependencies" / "downloads" / "three-0.159.0.tgz"
    if archive.exists():
        require(sha256(archive) == EXPECTED_ARCHIVE, "Pinned Three.js archive has changed")
    return {"mount_count":len(mounts),"families":sorted({d["family"] for d in mounts}),
            "class_affinities":sorted(CLASSES),"cue_count":len(cue_ids),"three_sha256":EXPECTED_THREE}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="out/mount-atelier", help="Workshop output directory under out/")
    args = parser.parse_args()
    output = (ROOT / args.output).resolve()
    require(output.is_relative_to((ROOT / "out").resolve()), "Output must remain under this repository's out/")
    designs = read_json(ASSETS / "designs.json")
    motion = read_json(ASSETS / "motion.json")
    sounds = read_json(ASSETS / "sounds.json")
    actors = read_json(ROOT / "assets" / "core" / "actor_art.json")
    report = validate(designs, motion, sounds, actors)
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("audio_draft", ROOT / "tools" / "render-audio-draft.py")
    audio = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(audio)
    patches = audio.Patches(sounds["patches"])
    sound_dir = output / "sounds"
    sound_dir.mkdir(parents=True, exist_ok=True)
    audio_report = {}
    for cue in sounds["cues"]:
        signal = audio.render_cue(cue, patches)
        audio_report[cue["id"]] = audio.write_wav(sound_dir / (cue["id"] + ".wav"), (signal,))
    template = (SOURCE / "workshop.template.html").read_text(encoding="utf-8")
    vendor = (SOURCE / "vendor" / "three.min.js").read_text(encoding="utf-8")
    payload = "const WORKSHOP_DATA=" + json.dumps({"designs":designs,"motion":motion,"actorArt":actors}, separators=(",", ":")) + ";"
    code = "\n".join((SOURCE / n).read_text(encoding="utf-8") for n in ("model.js", "animation.js", "preview.js"))
    # Script data is local but must not close its containing HTML script element.
    for marker, content in (("/* THREE_VENDOR */", vendor), ("/* WORKSHOP_DATA */", payload), ("/* WORKSHOP_CODE */", code)):
        require(template.count(marker) == 1, "Missing or repeated HTML assembly marker")
        template = template.replace(marker, content.replace("</script", "<\\/script"))
    (output / "Mount Atelier.html").write_text(template, encoding="utf-8")
    report["sounds"] = audio_report
    (output / "validation.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Built {report['mount_count']} mounts and {report['cue_count']} synthesized cues in {output}")
    print(f"Open: {output / 'Mount Atelier.html'}")


if __name__ == "__main__":
    main()
