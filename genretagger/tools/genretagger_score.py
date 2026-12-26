#!/usr/bin/env python3
"""Compares the output of genretagger_bench with annotations.

  genretagger_score.py giantsteps ANNOTATIONS/genre SCORES.jsonl
      GiantSteps Key: one Beatport genre per track, electronic music only.
  genretagger_score.py jamendo autotagging_genre.tsv autotagging_moodtheme.tsv SCORES.jsonl
      MTG-Jamendo: several genre and mood tags per track, of all kinds.

Prints how often the best style is right for each range of its score, which
shows where the minimum should be, and how well each mood tells tracks tagged
with it from tracks tagged with its opposite.
"""

import json
import sys
from collections import defaultdict
from pathlib import Path

LABELS = (Path(__file__).resolve().parent / "genretable/effnet-labels.txt").read_text(encoding="utf-8").splitlines()
MOODS = ["Happy", "Sad", "Aggressive", "Relaxed", "Party"]

# Discogs styles that count as right for a Beatport genre.
BEATPORT = {
    "breaks": {"Breaks", "Breakbeat", "Progressive Breaks", "Big Beat"},
    "deep-house": {"Deep House"},
    "drum-and-bass": {"Drum n Bass", "Jungle", "Halftime"},
    "dubstep": {"Dubstep"},
    "electro-house": {"Electro House"},
    "hard-dance": {"Hardstyle", "Hard Trance", "Hard House", "Jumpstyle", "Hands Up"},
    "hardcore hard-techno": {"Hardcore", "Hard Techno", "Gabber", "Happy Hardcore", "Schranz", "Speedcore"},
    "hip-hop": {label.split("---")[1] for label in LABELS if label.startswith("Hip Hop")},
    "house": {"House"},
    "minimal": {"Minimal", "Minimal Techno"},
    "progressive-house": {"Progressive House"},
    "psy-trance": {"Psy-Trance", "Goa Trance"},
    "tech-house": {"Tech House"},
    "techno": {"Techno", "Deep Techno", "Dub Techno", "Hard Techno", "Minimal Techno"},
    "trance": {"Trance", "Progressive Trance", "Tech Trance", "Hard Trance"},
}

# Discogs parents, or single styles, that count as right for a Jamendo tag. Vague tags are left out.
JAMENDO = {
    "ambient": {"Ambient", "Dark Ambient", "Drone", "New Age"},
    "blues": {"Blues", "Blues Rock"},
    "classical": {"Classical", "Modern Classical"},
    "country": {"Country", "Country Rock", "Bluegrass"},
    "electronic": {"Electronic"},
    "folk": {"Folk, World, & Country", "Folk Rock", "Acoustic"},
    "funk": {"Funk / Soul", "Jazz-Funk", "Funk Metal"},
    "hiphop": {"Hip Hop"},
    "house": {"House"},
    "jazz": {"Jazz"},
    "latin": {"Latin"},
    "metal": {"Metal", "Deathcore", "Metalcore", "Grindcore", "Thrash"},
    "newage": {"New Age", "Ambient"},
    "pop": {"Pop", "Synth-pop", "Dance-pop", "Pop Rock"},
    "punkrock": {"Punk", "Hardcore", "Oi"},
    "rap": {"Hip Hop"},
    "reggae": {"Reggae"},
    "rock": {"Rock"},
    "techno": {"Techno"},
    "trance": {"Trance"},
}

# Tags of tracks that should and should not get a mood. No tag means aggressive, so the genre stands in.
MOOD_TAGS = {
    "Happy": ({"happy", "fun", "upbeat", "positive"}, {"sad", "melancholic", "dark", "dramatic"}),
    "Sad": ({"sad", "melancholic"}, {"happy", "fun", "upbeat", "party", "energetic"}),
    "Aggressive": ({"metal", "punkrock", "hardrock", "heavymetal", "heavy"}, {"relaxing", "calm", "soft", "romantic"}),
    "Relaxed": ({"relaxing", "calm", "meditative", "soft"}, {"energetic", "action", "sport", "heavy", "metal"}),
    "Party": ({"party", "groovy", "dance", "house", "disco"}, {"sad", "calm", "meditative", "emotional", "soft"}),
}


def is_right(label, wanted):
    parent, style = label.split("---")
    return any(name in (parent, style) or (name[0].isupper() and style.endswith(" " + name)) for name in wanted)


def report_styles(tracks):
    """@p tracks: (scores, accepted names)."""
    bins = defaultdict(lambda: [0, 0])
    first = second = top5 = 0
    for scores, wanted in tracks:
        ranked = sorted(range(len(LABELS)), key=lambda i: -scores[i])
        hits = [is_right(LABELS[i], wanted) for i in ranked[:5]]
        first += hits[0]
        second += any(hits[:2])
        top5 += any(hits)
        for i, hit in zip(ranked[:4], hits):
            low = min(int(scores[i] * 20), 10)
            bins[low][0] += 1
            bins[low][1] += hit
    total = len(tracks)
    if not total:
        print("No tracks with matching style annotations")
        return
    print(f"{total} tracks: best style right {first / total:.1%}, one of the best two {second / total:.1%}, "
          f"of the best five {top5 / total:.1%}")
    print("score of a style (best four)   number   right")
    for low, (count, hits) in sorted(bins.items()):
        upper = "1.00" if low == 10 else f"{low / 20 + 0.05:.2f}"
        print(f"{low / 20:.2f} - {upper}{count:23}{hits / count:8.1%}")
    for minimum in (0.05, 0.075, 0.1, 0.125, 0.15, 0.2, 0.25, 0.3):
        clear = [t for t in tracks if max(t[0]) >= minimum]
        right = sum(is_right(LABELS[t[0].index(max(t[0]))], t[1]) for t in clear)
        print(f"minimum {minimum:.3f}: {len(clear) / total:.1%} of the tracks get a style, {right / max(1, len(clear)):.1%} "
              "of these a right one first")


def report_moods(tracks):
    """@p tracks: (scores, tags)."""
    for m, mood in enumerate(MOODS):
        yes_tags, no_tags = MOOD_TAGS[mood]
        yes = sorted(s[m] for s, tags in tracks if tags & yes_tags and not tags & no_tags)
        no = sorted(s[m] for s, tags in tracks if tags & no_tags and not tags & yes_tags)
        if not yes or not no:
            print(f"\n{mood}: {len(yes)} tracks with it, {len(no)} with the opposite, AUC unavailable")
            continue
        every = [s[m] for s, _ in tracks]
        auc = sum((a > b) + 0.5 * (a == b) for a in yes for b in no) / (len(yes) * len(no))
        print(f"\n{mood}: {len(yes)} tracks with it, {len(no)} with the opposite, AUC {auc:.2f}")
        print("minimum   found   false   right if both were equally common   of all tracks")
        for minimum in (0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 0.95):
            found = sum(s >= minimum for s in yes) / len(yes)
            false = sum(s >= minimum for s in no) / len(no)
            right = found / (found + false) if found + false else 0.0
            share = sum(s >= minimum for s in every) / len(every)
            print(f"{minimum:7.2f}{found:8.0%}{false:8.0%}{right:12.0%}{share:40.0%}")


def tags_of(path, tags):
    for line in Path(path).read_text(encoding="utf-8").splitlines()[1:]:
        fields = line.split("\t")
        tags[fields[3].split(".")[0]] |= {tag.split("---")[1] for tag in fields[5:]}


def main():
    if len(sys.argv) < 4 or sys.argv[1] not in ("giantsteps", "jamendo"):
        sys.exit(__doc__)
    results = {}
    failed = 0
    with open(sys.argv[-1], encoding="utf-8") as file:
        for line in file:
            result = json.loads(line)
            if "error" in result:
                failed += 1
            else:
                results[Path(result["file"])] = result
    print(f"{failed} files without scores")

    if sys.argv[1] == "giantsteps":
        tracks = []
        for path, result in results.items():
            genre = (Path(sys.argv[2]) / (path.stem + ".genre")).read_text(encoding="utf-8").strip()
            if genre in BEATPORT:
                tracks.append((result["styles"], BEATPORT[genre]))
        report_styles(tracks)
        return

    tags = defaultdict(set)
    for path in sys.argv[2:-1]:
        tags_of(path, tags)
    styles = []
    moods = []
    for path, result in results.items():
        names = tags[f"{path.parent.name}/{path.name.split('.')[0]}"]
        wanted = set().union(*(JAMENDO.get(name, set()) for name in names))
        if wanted:
            styles.append((result["styles"], wanted))
        moods.append((result["moods"], names))
    report_styles(styles)
    report_moods(moods)


if __name__ == "__main__":
    main()
