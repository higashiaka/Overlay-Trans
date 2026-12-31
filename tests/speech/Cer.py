"""Measure character error rate on a TSV manifest of 16kHz mono WAV and Japanese reference."""
import argparse
import os
from pathlib import Path
import subprocess
import unicodedata


def normalize(text):
    return "".join(c for c in unicodedata.normalize("NFKC", text)
                   if not c.isspace() and not unicodedata.category(c).startswith("P"))


def distance(reference, actual):
    row = list(range(len(actual) + 1))
    for i, left in enumerate(reference, 1):
        next_row = [i]
        for j, right in enumerate(actual, 1):
            next_row.append(min(row[j] + 1, next_row[-1] + 1, row[j-1] + (left != right)))
        row = next_row
    return row[-1]


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("manifest", type=Path)
    parser.add_argument("models", nargs="+")
    args = parser.parse_args()
    lines = args.manifest.read_text(encoding="utf-8-sig").splitlines()
    for model in args.models:
        errors = count = 0
        for line in lines:
            wav, text = line.split("\t", 1)
            reference = normalize(text)
            if not reference:
                parser.error("Empty transcript")
            actual = subprocess.check_output([args.exe, "transcribe", model,
                                              args.manifest.parent / wav, "ja"],
                                             stderr=subprocess.DEVNULL).decode("utf-8")
            errors += distance(reference, normalize(actual))
            count += len(reference)
        if not count:
            parser.error("No evaluation examples")
        print(os.path.basename(model), errors, count, f"CER={errors / count:.4f}")
