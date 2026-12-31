"""Score SegmentReplay TSV against YouTube srv3 captions. Prints numbers only, never caption text."""
import argparse
from collections import defaultdict
import html
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from Cer import distance, normalize


def captions(path):
    # Styled captions repeat the same line for shadows, so keep each nearby text once.
    seen, lines = {}, []
    for p in ET.parse(path).getroot().iter("p"):
        text = normalize(html.unescape("".join(p.itertext())).replace("\u200b", ""))
        # Sound effects and speaker labels are not speech.
        text = normalize(re.sub(r"[(（\[【].*?[)）\]】]", "", "".join(p.itertext()).replace("\u200b", ""))) if text else ""
        start = int(p.get("t", 0))
        if text and start - seen.get(text, -10000) > 1500:
            lines.append((start, text))
        if text:
            seen[text] = start
    return "".join(text for _, text in sorted(lines, key=lambda line: line[0]))


def percentile(values, part):
    values = sorted(values)
    return values[min(len(values) - 1, round(part * (len(values) - 1)))]


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("captions", type=Path)
    parser.add_argument("results", nargs="+", type=Path)
    args = parser.parse_args()
    print("model\tconfig\tsegments\tempty\tforced\tP50\tP95\tinfer_mean\tCER\tchars")
    for path in args.results:
        groups = defaultdict(lambda: defaultdict(list))
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            row = line.split("\t")
            groups[row[0]][row[1]].append(row)
        for config, files in groups.items():
            rows = [row for group in files.values() for row in group]
            errors = count = 0
            for name, group in files.items():
                reference = captions(args.captions / f"{name}.ja.srv3")
                errors += distance(reference, normalize("".join(row[8] for row in group)))
                count += len(reference)
            delay = [float(row[5]) for row in rows]
            print(path.stem, config, len(rows), sum(not row[8].strip() for row in rows), sum(int(row[7]) for row in rows),
                  round(percentile(delay, .5)), round(percentile(delay, .95)),
                  round(sum(float(row[6]) for row in rows) / len(rows)), f"{errors / count:.2%}", count, sep="\t")
