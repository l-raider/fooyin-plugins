#!/usr/bin/env python3
"""Scores keyanalyzer_bench output against annotated keys.

    keyanalyzer_score.py ANNOTATION_DIR RESULTS.tsv...

ANNOTATION_DIR holds one NAME.key file per track, such as "Eb minor", as in the
GiantSteps Key dataset. Every annotated track counts: one without a key scores
zero, whether the detector found none, the file is missing or did not decode.

Weighted (MIREX) score as in mir_eval: same key 1, a fifth above in the same
mode 0.5, relative 0.3, parallel 0.2. Fifths below score nothing there and are
listed separately.
"""

import collections
import csv
import pathlib
import sys

NOTES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
WEIGHTS = {"exact": 1.0, "fifth up": 0.5, "relative": 0.3, "parallel": 0.2}
COLUMNS = ["exact", "fifth up", "fifth down", "relative", "parallel", "unrelated", "no key", "undecoded", "missing"]


def parse(text):
    """(tonic, is_major) of "Eb minor", "Ebm" or "Eb"."""
    text = text.strip()
    if " " in text:
        name, mode = text.split()
        major = {"major": True, "minor": False}[mode]
    else:
        major = not text.endswith("m")
        name = text.removesuffix("m")
    tonic = NOTES[name[0]] + name.count("#") - name[1:].count("b")
    return tonic % 12, major


def classify(reference, estimate):
    (ref, ref_major), (est, est_major) = reference, estimate
    if reference == estimate:
        return "exact"
    if ref_major == est_major:
        return {7: "fifth up", 5: "fifth down"}.get((est - ref) % 12, "unrelated")
    if est == ref:
        return "parallel"
    if (est - ref) % 12 == (9 if ref_major else 3):
        return "relative"
    return "unrelated"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    annotations = {path.stem: parse(path.read_text()) for path in pathlib.Path(sys.argv[1]).glob("*.key")}
    if not annotations:
        sys.exit(f"no .key files in {sys.argv[1]}")

    print("\t".join(["results", "tracks", "MIREX %"] + [f"{column} %" for column in COLUMNS]))
    for results in sys.argv[2:]:
        counts = collections.Counter()
        seen = set()
        with open(results, newline="", encoding="utf-8") as file:
            rows = list(csv.reader(file, delimiter="\t"))[1:]
        for path, key, _, status in rows:
            name = pathlib.Path(path).stem
            if name not in annotations or name in seen:
                sys.exit(f"{results}: {name} has no annotation or occurs twice")
            seen.add(name)
            if key != "-":
                counts[classify(annotations[name], parse(key))] += 1
            else:
                counts["no key" if status == "no key" else "undecoded"] += 1
        counts["missing"] = len(annotations) - len(seen)
        score = sum(weight * counts[kind] for kind, weight in WEIGHTS.items())
        numbers = [score] + [counts[column] for column in COLUMNS]
        print("\t".join([results, str(len(annotations))] + [f"{100 * n / len(annotations):.1f}" for n in numbers]))


if __name__ == "__main__":
    main()
