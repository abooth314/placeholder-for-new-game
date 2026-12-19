"""Render the editable audio draft to WAVs and an offline audition page."""

import argparse
from array import array
import hashlib
from html import escape
import json
import math
from pathlib import Path
import random
import re
import sys
from tempfile import TemporaryDirectory
import wave
import zlib


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "tools" / "audio-draft"
OUTPUT = ROOT / "out" / "audio-draft"
RATE = 48000
LOOP_BLEND = 0.18
PLACEMENTS = ("point", "moving", "area", "listener")
IDENTIFIER = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*(?::[a-z0-9]+(?:-[a-z0-9]+)*)?\Z")


def frames(seconds):
    return round(seconds * RATE)


def seed(name):
    return zlib.crc32(name.encode("utf-8"))


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate JSON key {key!r}")
        result[key] = value
    return result


def load(name, key):
    path = (SOURCE if name == "scenes.json" else ROOT / "assets" / "core" / "audio") / name
    with path.open(encoding="utf-8") as stream:
        document = json.load(stream, object_pairs_hook=unique_object)
    if document.get("schema") != 1 or key not in document:
        raise ValueError(f"{path.name} needs schema 1 and {key!r}")
    return document[key]


def number(value, minimum, maximum, field):
    if type(value) not in (int, float) or not minimum <= value <= maximum:
        raise ValueError(f"{field} must be in [{minimum}, {maximum}]")
    return value


def identifier(name):
    if not isinstance(name, str) or not IDENTIFIER.fullmatch(name):
        raise ValueError(f"Invalid audio ID {name!r}")
    return name


def pair(value):
    return (value, value) if isinstance(value, (int, float)) else value


def mix(output, source, start=0, gain=1, speed=1):
    if start < 0:
        raise ValueError("Layer start must be nonnegative")
    count = min(len(output) - start, 1 + int((len(source) - 1) / speed))
    if speed == 1:
        for index in range(count):
            output[start + index] += source[index] * gain
        return
    for index in range(count):
        position = index * speed
        first = int(position)
        second = min(first + 1, len(source) - 1)
        fraction = position - first
        output[start + index] += (source[first] * (1 - fraction) + source[second] * fraction) * gain


def tone(component, count, rng):
    start_hz, end_hz = pair(component["hz"])
    number(start_hz, 15, 12000, "start frequency")
    number(end_hz, 15, 12000, "end frequency")
    signal = [0.0] * count
    decay = component.get("decay")
    for ratio, gain in component.get("partials", [[1, 1]]):
        number(ratio, 0.1, 24, "partial ratio")
        number(gain, 0, 2, "partial gain")
        # Keep harmonics below Nyquist even at the highest layer playback rate.
        if max(start_hz, end_hz) * ratio >= RATE * 0.21:
            continue
        phase = 0 if ratio == 1 else rng.uniform(0, math.tau)
        step = math.tau * ratio * start_hz / RATE
        sweep = math.tau * ratio * (end_hz - start_hz) / (RATE * count)
        damping = math.exp(-0.32 * max(0, ratio - 1) / (decay * RATE)) if decay else 1
        for index in range(count):
            signal[index] += math.sin(phase) * gain
            phase += step
            step += sweep
            gain *= damping
    return signal


def noise(component, count, rng):
    low, high = component["band"]
    number(low, 0, 14000, "noise low cutoff")
    number(high, low + 1, 19000, "noise high cutoff")
    low_step = -math.expm1(-math.tau * low / RATE)
    high_step = -math.expm1(-math.tau * high / RATE)
    low_state = high_state = smooth = 0.0
    signal = [0.0] * count
    draw = rng.random
    for index in range(count):
        high_state += high_step * (2 * draw() - 1 - high_state)
        smooth += high_step * (high_state - smooth)
        low_state += low_step * (smooth - low_state)
        signal[index] = smooth - low_state
    rms = math.sqrt(sum(sample * sample for sample in signal) / count)
    return [sample * 0.32 / max(0.001, rms) for sample in signal]


def shaped_component(component, rng):
    seconds = number(component["seconds"], 0.006, 14, "component duration")
    count = frames(seconds)
    gain = number(component["gain"], 0.001, 2, "component gain")
    attack = max(1, frames(number(component.get("attack", 0.003), 0, seconds, "attack")))
    release = max(1, frames(number(component.get("release", 0.016), 0, seconds, "release")))
    decay = component.get("decay")
    if decay is not None:
        number(decay, 0.004, 30, "decay")
    decay_step = math.exp(-1 / (decay * RATE)) if decay else 1
    mod_hz, mod_depth = component.get("mod", [0, 0])
    number(mod_hz, 0, 180, "modulation rate")
    number(mod_depth, 0, 1, "modulation depth")
    modulation = math.tau * mod_hz / RATE
    if component["kind"] == "tone":
        signal = tone(component, count, rng)
    elif component["kind"] == "noise":
        signal = noise(component, count, rng)
    else:
        raise ValueError(f"Unknown component kind {component['kind']!r}")
    for index in range(count):
        rise = min(1, index / attack)
        fall = min(1, (count - 1 - index) / release)
        flutter = 1 - mod_depth * (0.5 - 0.5 * math.sin(index * modulation))
        signal[index] *= gain * rise * fall * flutter
        gain *= decay_step
    return signal


class Patches:
    def __init__(self, definitions):
        self.definitions = definitions
        self.cache = {}
        for name in definitions:
            identifier(name)

    def render(self, name, variation):
        key = name, variation
        if key not in self.cache:
            rng = random.Random(seed(f"{name}/{variation}"))
            components = self.definitions[name]
            try:
                layers = [(frames(number(item.get("at", 0), 0, 14, "component start")),
                           shaped_component(item, rng)) for item in components]
                output = [0.0] * max(start + len(signal) for start, signal in layers)
                for start, signal in layers:
                    mix(output, signal, start)
            except (KeyError, TypeError, ValueError) as error:
                raise ValueError(f"Patch {name}: {error}") from error
            self.cache[key] = array("f", output)
        return self.cache[key]


def match_peak(signal, target):
    peak = max(map(abs, signal))
    if peak < 1e-6 or not math.isfinite(peak):
        raise ValueError("Silent or invalid waveform")
    scale = target / peak
    return array("f", (sample * scale for sample in signal))


def fade_edges(signal, fade_in, fade_out):
    for index in range(fade_in):
        signal[index] *= index / fade_in
    for index in range(fade_out):
        signal[-1 - index] *= index / fade_out


def lowpass(signal, hz):
    step = -math.expm1(-math.tau * hz / RATE)
    state = 0.0
    output = []
    for sample in signal:
        state += step * (sample - state)
        output.append(state)
    return output


def layer_cue(output, layer, patches, rng):
    start = number(layer.get("at", 0), 0, len(output) / RATE, "layer start")
    gain = number(layer.get("gain", 1), 0.001, 2, "layer gain")
    speed = number(layer.get("speed", 1), 0.35, 2.2, "layer speed")
    count = number(layer.get("count", 1), 1, 96, "repeat count")
    spacing = number(layer.get("spacing", 0), 0, 5, "repeat spacing")
    jitter = number(layer.get("jitter", 0), 0, spacing, "repeat jitter")
    falloff = number(layer.get("falloff", 1), 0.25, 1, "repeat falloff")
    if type(count) is not int or (count > 1 and spacing <= 0):
        raise ValueError("Repeated layers need an integer count and a positive spacing")
    cutoff = layer.get("lowpass")
    if cutoff is not None:
        number(cutoff, 35, 16000, "layer low-pass frequency")
    for index in range(count):
        offset = max(0, start + index * spacing + (rng.uniform(-jitter, jitter) if index else 0))
        if frames(offset) >= len(output):
            raise ValueError(f"Layer {layer['patch']} starts past the cue end")
        take = patches.render(layer["patch"], rng.randrange(2))
        if cutoff is not None:
            take = lowpass(take, cutoff)
        rate = speed * (rng.uniform(0.94, 1.06) if count > 1 else 1)
        strength = gain * (rng.uniform(0.78, 1.16) if count > 1 else 1)
        mix(output, take, frames(offset), strength, rate)
        gain *= falloff


def render_cue(cue, patches):
    seconds = number(cue["seconds"], 0.06, 14, "cue duration")
    peak = number(cue["peak"], 0.05, 0.95, "cue peak")
    rng = random.Random(seed(cue["id"]))
    overlap = frames(LOOP_BLEND) if cue.get("loop") else 0
    output = [0.0] * (frames(seconds) + overlap)
    for layer in cue["layers"]:
        layer_cue(output, layer, patches, rng)
    if overlap:
        if len(output) <= 2 * overlap:
            raise ValueError("Loop is too short for the crossfade")
        # The final crossfade leads back into the original head, where the loop starts.
        for index in range(overlap):
            blend = 0.5 - 0.5 * math.cos(math.pi * index / (overlap - 1))
            tail = len(output) - overlap + index
            output[tail] = output[tail] * (1 - blend) + output[index] * blend
        output = output[overlap:]
    else:
        fade_edges(output, frames(0.001), min(frames(0.015), len(output) // 4))
    return match_peak(output, peak)


def spatial_track(output, track, signal, loop):
    start = frames(number(track["at"], 0, len(output[0]) / RATE, "track start"))
    duration = frames(number(track["seconds"], 0.04, 25, "track duration"))
    gain = number(track["gain"], 0.001, 2, "track gain")
    attack, release = (frames(value) for value in track.get("fades", [0.012, 0.08]))
    if start + duration > len(output[0]):
        raise ValueError("Track extends past the scene")
    route = track["path"]
    if not route or route[0][0] != 0 or any(a[0] >= b[0] for a, b in zip(route, route[1:])):
        raise ValueError("Track path times must increase from zero")
    for time, pan, distance in route:
        number(time, 0, track["seconds"], "path time")
        number(pan, -1, 1, "pan")
        number(distance, 0, 150, "distance")
    segment = 0
    low = [0.0, 0.0]
    direction = (-1, 1)
    cut = number(track.get("muffle", 0), 0, 0.9, "muffling")
    for index in range(duration):
        time = index / RATE
        if segment + 1 < len(route) and time > route[segment + 1][0]:
            segment += 1
        first, pan, distance = route[segment]
        if segment + 1 < len(route):
            last, next_pan, next_distance = route[segment + 1]
            blend = (time - first) / (last - first)
            pan += blend * (next_pan - pan)
            distance += blend * (next_distance - distance)
        near = max(0, distance - 1.5) / 8
        level = gain / (1 + 0.78 * near + 0.12 * near * near)
        level *= min(1, index / max(1, attack), (duration - 1 - index) / max(1, release))
        for ear in (0, 1):
            side = direction[ear] * pan * 0.94
            far = max(0, -side)
            offset = index - 0.00057 * RATE * far
            if offset < 0 or (offset >= len(signal) and not loop):
                continue
            previous = int(offset)
            fraction = offset - previous
            value = signal[previous % len(signal)] * (1 - fraction)
            if loop or previous + 1 < len(signal):
                value += signal[(previous + 1) % len(signal)] * fraction
            filter_step = max(0.055, (1 - cut) / (1 + 0.032 * distance + 2.2 * far))
            low[ear] += filter_step * (value - low[ear])
            output[ear][start + index] += level * low[ear] * math.sqrt((1 + side) * 0.5)


def render_scene(scene, bank):
    length = frames(number(scene["seconds"], 1, 30, "scene duration"))
    output = ([0.0] * length, [0.0] * length)
    for track in scene["tracks"]:
        cue, signal = bank[track["cue"]]
        spatial_track(output, track, signal, cue.get("loop", False))
    peak = max(max(map(abs, channel)) for channel in output)
    if peak < 1e-6 or not math.isfinite(peak):
        raise ValueError("Silent or invalid scene")
    gain = 0.83 / peak
    for channel in output:
        fade_edges(channel, frames(0.004), frames(0.03))
    return tuple([sample * gain for sample in channel] for channel in output)


def write_wav(path, channels):
    pcm = array("h", (round(sample * 32767) for frame in zip(*channels) for sample in frame))
    if sys.byteorder != "little":
        pcm.byteswap()
    with wave.open(str(path), "wb") as stream:
        stream.setparams((len(channels), 2, RATE, 0, "NONE", "not compressed"))
        stream.writeframes(pcm.tobytes())
    peak = max(max(map(abs, channel)) for channel in channels)
    rms = math.sqrt(sum(sample * sample for channel in channels for sample in channel) / len(pcm))
    return {
        "channels": len(channels),
        "frames": len(channels[0]),
        "peak_dbfs": round(20 * math.log10(peak), 2),
        "rms_dbfs": round(20 * math.log10(rms), 2),
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
    }


def validate_cue(cue, ordinal, bank):
    name = identifier(cue["id"])
    if name in bank or cue["n"] != ordinal or not cue["title"].strip() or not cue["layers"]:
        raise ValueError(f"Invalid identity, number, title or layers for cue {name}")
    if cue["placement"] not in PLACEMENTS or type(cue.get("loop", False)) is not bool:
        raise ValueError(f"Invalid placement or loop value for cue {name}")


def audition_row(record, description):
    file = escape(record["file"], quote=True)
    title = escape(record["title"])
    loop = "true" if record.get("loop") else "false"
    return (
        '<li><button type="button" data-audio="' + file + '" data-loop="' + loop +
        '" aria-label="Play ' + escape(record["title"], quote=True) + '">Play</button>'
        '<span><strong>' + title + '</strong><small>' + escape(description) +
        '</small></span><a href="' + file + '">WAV</a></li>'
    )


def audition_page(template, cues, scenes):
    sections = ['<section><h2>Stereo scenes</h2><ul>']
    for scene in scenes:
        sections.append(audition_row(scene, scene["description"]))
    sections.append("</ul></section>")
    group = None
    for cue in cues:
        if cue["group"] != group:
            if group:
                sections.append("</ul></section>")
            group = cue["group"]
            sections.append(f"<section><h2>{escape(group)}</h2><ul>")
        mode = "loop" if cue.get("loop") else "one-shot"
        detail = f'{cue["n"]:03d} · {cue["seconds"]:g} s · {cue["placement"]} · {mode}'
        sections.append(audition_row(cue, detail))
    sections.append("</ul></section>")
    return (template.replace("{{COUNT}}", str(len(cues)))
            .replace("{{SCENE_COUNT}}", str(len(scenes)))
            .replace("{{ROWS}}", "\n".join(sections)))


def render(output):
    patches = Patches(load("patches.json", "patches"))
    groups = load("cues.json", "groups")
    scenes = load("scenes.json", "scenes")
    template = (SOURCE / "audition.html").read_text(encoding="utf-8")
    for directory in ("cues", "scenes"):
        (output / directory).mkdir(parents=True, exist_ok=True)
    bank = {}
    cue_records = []
    for group in groups:
        for cue in group["cues"]:
            validate_cue(cue, len(cue_records) + 1, bank)
            try:
                signal = render_cue(cue, patches)
            except (KeyError, TypeError, ValueError) as error:
                raise ValueError(f"Cue {cue['n']} ({cue['id']}): {error}") from error
            # Windows filenames cannot contain the namespace colon accepted by
            # the native cue bank; the ordinal keeps the exported names unique.
            filename = f'cues/{cue["n"]:03d}-{cue["id"].replace(":", "-")}.wav'
            stats = write_wav(output / filename, (signal,))
            summary = {key: value for key, value in cue.items() if key != "layers"}
            cue_records.append(dict(summary, group=group["title"], file=filename, **stats))
            bank[cue["id"]] = cue, signal
        print(f'{group["title"]}: {len(group["cues"])} cues', flush=True)
    scene_records = []
    for scene in scenes:
        name = identifier(scene["id"])
        filename = f"scenes/{name}.wav"
        stats = write_wav(output / filename, render_scene(scene, bank))
        summary = {key: value for key, value in scene.items() if key != "tracks"}
        scene_records.append(dict(summary, file=filename, **stats))
    manifest = {"schema": 1, "sample_rate": RATE, "cues": cue_records, "scenes": scene_records}
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (output / "index.html").write_text(audition_page(template, cue_records, scene_records), encoding="utf-8")
    return len(cue_records), len(scene_records)


def publish(output):
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".audio-draft-", dir=output.parent) as temporary:
        staged = Path(temporary)
        cue_count, scene_count = render(staged)
        for directory in ("cues", "scenes"):
            target = output / directory
            if output not in target.resolve().parents:
                raise ValueError(f"Preview directory leaves the output folder: {target}")
            target.mkdir(parents=True, exist_ok=True)
            for sound in (staged / directory).iterdir():
                sound.replace(target / sound.name)
        for name in ("manifest.json", "index.html"):
            (staged / name).replace(output / name)
    print(f"Rendered {cue_count} cues and {scene_count} stereo scenes to {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=OUTPUT, help="destination within the repository's out directory")
    args = parser.parse_args()
    output = (ROOT / args.output).resolve()
    out_root = (ROOT / "out").resolve()
    if ROOT not in out_root.parents or out_root not in output.parents:
        parser.error("--output must be a subdirectory of out/")
    try:
        publish(output)
    except (KeyError, OSError, TypeError, ValueError) as error:
        parser.exit(1, f"Audio draft: {error}\n")


if __name__ == "__main__":
    main()
