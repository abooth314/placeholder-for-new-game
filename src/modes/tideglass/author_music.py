"""Author Tideglass's original gothic suite using the native schema-1 score.

Run from any directory; --check verifies the checked-in recipe without writing.
No samples, MIDI imports, external instruments or third-party melodies are used.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parent
DESTINATION = ROOT / "content/audio/music.json"
INSTRUMENTS = {
    "cello": {"wave": "bow", "attack": .24, "release": .48,
              "tremolo": [4.1, .055]},
    "violas": {"wave": "bow", "attack": .65, "release": .8,
               "tremolo": [.31, .09]},
    "violin": {"wave": "bow", "attack": .16, "release": .36,
               "tremolo": [4.6, .085]},
    "oboe": {"wave": "reed", "attack": .105, "release": .29,
             "tremolo": [4.3, .065]},
    "organ": {"wave": "reed", "attack": .8, "release": 1.1},
    "pedal": {"wave": "sine", "attack": .38, "release": .7},
    "harp": {"wave": "pluck", "attack": .009, "release": .34, "decay": .68},
    "bell": {"wave": "bell", "attack": .018, "release": 1.6, "decay": 2.1},
    "timpani": {"wave": "drum", "attack": .004, "release": .17, "decay": .26},
    "brush": {"wave": "shaker", "attack": .012, "release": .09, "decay": .1},
    "mist": {"wave": "air", "attack": 1.4, "release": 1.8,
             "tremolo": [.16, .12]},
}


class Score:
    def __init__(self, slug, title, bpm, beats, bars):
        self.bar = beats * 4
        self.total = self.bar * bars
        self.data = dict(id=f"tideglass:{slug}", title=title, bpm=bpm,
                         steps_per_beat=4, loop_steps=self.total, gain=.76,
                         instruments=INSTRUMENTS, notes=[])

    def note(self, at, voice, pitch, length, gain, pan=0):
        # Leave the last half-beat for the room to fall quiet before the next cue.
        length = min(length, self.total - 2 - at)
        if at >= 0 and length > 0 and gain > 0:
            self.data["notes"].append(
                [at, voice, pitch, length, round(gain, 5), round(pan, 3)])

    def chord(self, at, pitches, length, gain):
        for key, pan in zip(pitches, [-.46, .12, .48]):
            self.note(at, "violas", key, length, gain, pan)

    def melody(self, bar, phrase, voice, gain, transpose=0, echo=True):
        for offset, key, length in phrase:
            at = bar * self.bar + offset
            self.note(at, voice, key + transpose, length, gain, -.14)
            if echo:
                self.note(at + 2, voice, key + transpose, length, gain * .13, .5)

    def finish(self):
        self.data["notes"].sort(key=lambda n: (n[0], n[1], n[2]))
        return self.data


# Each tuple is a voiced chord (root in the bass, then three inner voices).
DM, BF, GM, A = (38, 57, 62, 65), (34, 53, 58, 62), (31, 55, 58, 62), (33, 57, 61, 64)
F, C, EF = (29, 53, 57, 60), (36, 55, 60, 64), (39, 55, 58, 63)


def blackwater():
    """48 bars of 6/8: bell prelude, two statements, lift, reprise and coda."""
    score = Score("bells_over_blackwater", "Bells over Blackwater", 78, 3, 48)
    theme = [
        [(0, 69, 3), (4, 74, 2), (6, 77, 3), (10, 76, 2)],
        [(0, 74, 4), (6, 72, 2), (8, 69, 4)],
        [(0, 70, 3), (4, 74, 2), (6, 72, 2), (8, 69, 4)],
        [(0, 67, 4), (6, 64, 2), (8, 65, 3)],
        [(0, 69, 2), (2, 70, 2), (4, 69, 2), (6, 65, 4)],
        [(0, 67, 4), (6, 72, 3), (10, 70, 2)],
        [(0, 69, 3), (4, 67, 2), (6, 65, 4)],
        [(0, 64, 4), (6, 61, 2), (8, 64, 3)],
    ]
    middle = [
        [(0, 77, 4), (6, 74, 2), (8, 70, 4)],
        [(0, 76, 3), (4, 79, 2), (6, 76, 4)],
        [(0, 81, 4), (6, 79, 2), (8, 77, 4)],
        [(0, 76, 4), (6, 72, 4)],
        [(0, 74, 3), (4, 77, 2), (6, 74, 4)],
        [(0, 75, 4), (6, 74, 2), (8, 70, 4)],
        [(0, 73, 4), (6, 76, 4)],
        [(0, 74, 9)],
    ]
    harmony = [DM, DM, BF, GM, F, C, GM, A]
    bridge = [BF, C, F, C, GM, EF, A, DM]
    for bar in range(48):
        intro, outro = bar < 4, bar >= 44
        middle_section = 20 <= bar < 28
        coda = 36 <= bar < 44
        chord = ([DM, BF, GM, A][bar % 4] if intro else
                 [BF, GM, A, DM][bar - 44] if outro else
                 bridge[(bar - 20) % 8] if middle_section else harmony[(bar - 4) % 8])
        at, (root, *inner) = bar * 12, chord
        dynamics = .56 if intro or outro else .73 if coda else 1.
        score.chord(at, inner, 12, .045 * dynamics)
        score.note(at, "cello", root + 12, 11, .083 * dynamics, -.24)
        score.note(at, "pedal", root, 11, .052 * dynamics)
        if bar % 4 == 0:
            score.note(at, "bell", root + 36, 22, .086 * dynamics, .3)
        if intro or outro:
            score.note(at, "organ", inner[0], 12, .034, .15)
            if bar % 2 == 0:
                score.note(at, "mist", root + 36, 22, .025, -.35)
        if not intro and bar < 44:
            arpeggio = [inner[0], inner[1], inner[2], inner[1], inner[0] + 12, inner[1]]
            for n, key in enumerate(arpeggio):
                score.note(at + 2 * n, "harp", key + 12, 4,
                           (.031 if n % 3 else .04) * dynamics, .35 if n % 2 else -.35)
            if not coda:
                score.note(at, "timpani", 38, 3, .07)
                score.note(at + 6, "timpani", 45, 2, .042, .1)
                score.note(at + 4, "brush", 62, 1, .032, -.25)
                score.note(at + 10, "brush", 62, 1, .025, .25)
            phrase = middle[(bar - 20) % 8] if middle_section else theme[(bar - 4) % 8]
            voice = "violin" if 12 <= bar < 28 else "oboe"
            score.melody(bar, phrase, voice, .115 * dynamics,
                         transpose=-12 if coda else 0)
            if 28 <= bar < 36 and bar % 2 == 0:
                score.note(at + 6, "violin", inner[2] + 12, 5, .045, .25)
    return score.finish()


def procession():
    """40 bars of 4/4: muted tread, an answering march and a restrained climax."""
    score = Score("the_iron_procession", "The Iron Procession", 92, 4, 40)
    gm, ef, bf, dm, cm, d = ((31, 55, 58, 62), (39, 55, 58, 63), (34, 53, 58, 62),
                            (38, 53, 57, 62), (36, 55, 60, 63), (38, 54, 57, 62))
    harmony = [gm, ef, bf, d, gm, cm, ef, d]
    bridge = [cm, gm, ef, bf, cm, ef, d, d]
    theme = [
        [(0, 67, 3), (4, 70, 3), (8, 69, 2), (10, 67, 2), (12, 74, 3)],
        [(0, 75, 6), (8, 74, 3), (12, 70, 3)],
        [(0, 72, 3), (4, 74, 3), (8, 77, 6)],
        [(0, 78, 3), (4, 74, 3), (8, 69, 6)],
        [(0, 70, 2), (2, 69, 2), (4, 67, 6), (12, 62, 3)],
        [(0, 63, 6), (8, 67, 3), (12, 72, 3)],
        [(0, 70, 3), (4, 67, 3), (8, 63, 6)],
        [(0, 66, 6), (8, 69, 3), (12, 66, 3)],
    ]
    middle = [
        [(0, 72, 6), (8, 75, 6)], [(0, 74, 6), (8, 70, 6)],
        [(0, 79, 3), (4, 77, 3), (8, 75, 6)], [(0, 77, 6), (8, 74, 6)],
        [(0, 75, 6), (8, 72, 3), (12, 67, 3)], [(0, 70, 6), (8, 67, 6)],
        [(0, 69, 6), (8, 66, 6)], [(0, 62, 12)],
    ]
    for bar in range(40):
        intro, outro = bar < 4, bar >= 36
        chord = ([gm, ef, cm, d][bar] if intro else
                 [ef, cm, d, gm][bar - 36] if outro else
                 bridge[(bar - 20) % 8] if 20 <= bar < 28 else harmony[(bar - 4) % 8])
        at, (root, *inner) = bar * 16, chord
        dynamics = .53 if intro or outro else 1.05 if 28 <= bar < 36 else .88
        score.chord(at, inner, 16, .038 * dynamics)
        score.note(at, "pedal", root, 15, .052 * dynamics)
        for beat in range(4):
            score.note(at + beat * 4, "cello", root + (12 if beat % 2 == 0 else 19),
                       3, .077 * dynamics, -.25)
        if bar % 4 == 0:
            score.note(at, "bell", root + 36, 24, .074 * dynamics, .32)
        if not outro:
            for offset, gain, key in [(0, .08, 31), (6, .035, 38), (8, .064, 31), (14, .037, 38)]:
                score.note(at + offset, "timpani", key, 2, gain * dynamics)
            for offset in [4, 12]:
                score.note(at + offset, "brush", 64, 2, .042 * dynamics, .3)
        if not intro and not outro:
            for n, key in enumerate([inner[0], inner[1], inner[2], inner[1]] * 2):
                score.note(at + n * 2, "harp", key + 12, 2, .031 * dynamics,
                           -.4 if n % 2 else .4)
            is_middle = 20 <= bar < 28
            score.melody(bar, (middle if is_middle else theme)[(bar - 4) % 8],
                         "oboe" if is_middle else "violin", .12 * dynamics)
            if 28 <= bar < 36:
                score.note(at, "organ", inner[0], 15, .031, .2)
        else:
            score.note(at, "organ", inner[1], 15, .033, .16)
    return score.finish()


def lanterns():
    """40 bars of 3/4: a low reed lament, answering strings and an open ending."""
    score = Score("lanterns_for_the_fallen", "Lanterns for the Fallen", 66, 3, 40)
    em, c, am, b, g, d = ((40, 55, 59, 64), (36, 55, 60, 64), (33, 57, 60, 64),
                         (35, 54, 59, 63), (31, 55, 59, 62), (38, 54, 57, 62))
    harmony = [em, c, am, b, em, g, am, b]
    bridge = [c, g, d, em, am, c, b, em]
    theme = [
        [(0, 71, 5), (6, 67, 3), (10, 66, 2)],
        [(0, 64, 7), (8, 67, 3)],
        [(0, 69, 5), (6, 72, 3), (10, 71, 2)],
        [(0, 66, 7), (8, 63, 3)],
        [(0, 64, 3), (4, 66, 3), (8, 67, 3)],
        [(0, 71, 5), (6, 74, 5)],
        [(0, 72, 3), (4, 71, 3), (8, 69, 3)],
        [(0, 66, 7), (8, 63, 3)],
    ]
    middle = [
        [(0, 76, 7), (8, 72, 3)], [(0, 74, 5), (6, 71, 5)],
        [(0, 69, 3), (4, 74, 3), (8, 78, 3)], [(0, 79, 7), (8, 76, 3)],
        [(0, 76, 5), (6, 72, 5)], [(0, 71, 3), (4, 72, 3), (8, 76, 3)],
        [(0, 75, 7), (8, 71, 3)], [(0, 76, 9)],
    ]
    for bar in range(40):
        intro, outro = bar < 4, bar >= 36
        chord = ([em, c, am, b][bar] if intro else
                 [c, am, b, em][bar - 36] if outro else
                 bridge[(bar - 20) % 8] if 20 <= bar < 28 else harmony[(bar - 4) % 8])
        at, (root, *inner) = bar * 12, chord
        dynamics = .58 if intro or outro else .92 if 20 <= bar < 28 else .79
        score.chord(at, inner, 12, .048 * dynamics)
        score.note(at, "cello", root, 11, .079 * dynamics, -.2)
        score.note(at, "organ", inner[0] - 12, 11, .029 * dynamics, .16)
        if bar % 4 == 0:
            score.note(at, "bell", root + 36, 24, .072 * dynamics, .36)
        if bar % 2 == 0:
            score.note(at, "mist", inner[2] + 12, 22, .018, -.4)
        if not intro and not outro:
            for offset, key in [(0, inner[0]), (4, inner[1]), (8, inner[2])]:
                score.note(at + offset, "harp", key + 12, 6, .036 * dynamics, .32)
            is_middle = 20 <= bar < 28
            score.melody(bar, (middle if is_middle else theme)[(bar - 4) % 8],
                         "violin" if is_middle else "oboe", .135 * dynamics)
            if 28 <= bar < 36 and bar % 2 == 1:
                score.note(at + 4, "violin", inner[1] + 12, 7, .038, .26)
    return score.finish()


def recipe():
    tracks = [blackwater(), procession(), lanterns()]
    return {"schema": 1, "tracks": tracks,
            "playlists": {"tideglass:reach": [track["id"] for track in tracks]}}


def serialize(data):
    # One complete note per line keeps the score directly editable and diffable.
    header = '{\n  "schema": 1,\n  "tracks": [\n'
    tracks = []
    for track in data["tracks"]:
        body = json.dumps({key: value for key, value in track.items() if key != "notes"}, indent=2)
        body = "\n".join("    " + line for line in body[:-2].splitlines())
        notes = ",\n".join("        " + json.dumps(note) for note in track["notes"])
        tracks.append(body + ',\n      "notes": [\n' + notes + '\n      ]\n    }')
    tail = json.dumps(data["playlists"], indent=2)
    return header + ",\n".join(tracks) + '\n  ],\n  "playlists": ' + tail + '\n}\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = recipe()
    text = serialize(data)
    # Round-trip before publishing authored content.
    if json.loads(text) != data:
        raise ValueError("Score serialization changed the recipe")
    if args.check:
        if DESTINATION.read_text(encoding="utf-8") != text:
            raise SystemExit("Tideglass music differs from its authoring recipe")
    else:
        DESTINATION.parent.mkdir(parents=True, exist_ok=True)
        DESTINATION.write_text(text, encoding="utf-8", newline="\n")
    for track in data["tracks"]:
        seconds = 60 * track["loop_steps"] / (track["bpm"] * track["steps_per_beat"])
        print(f'{track["title"]}: {seconds:.2f}s; {len(track["notes"])} notes')


if __name__ == "__main__":
    main()
