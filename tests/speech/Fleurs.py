"""Optional evaluation on a fixed prefix of the Google FLEURS ja_jp validation split.

Uses temporary PCM16 copies of the original float WAVs. No model, sample or
transcription is uploaded. Dataset attribution and terms: https://huggingface.co/datasets/google/fleurs
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import urllib.parse
import urllib.request

URL = "https://datasets-server.huggingface.co/first-rows?dataset=google%2Ffleurs&config=ja_jp&split=validation"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("models", nargs="+")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--count", type=int, default=12, choices=range(1, 51))
    args = parser.parse_args()
    with urllib.request.urlopen(URL, timeout=20) as response:
        rows = json.load(response)["rows"]
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        selected = {}
        manifest = root / "reference.tsv"
        for record in rows:
            row = record["row"]
            if row["id"] in selected or not 0 < row["num_samples"] <= 480000:
                continue
            src = row["audio"][0]["src"]
            parsed = urllib.parse.urlsplit(src)
            if parsed.scheme != "https" or parsed.hostname != "datasets-server.huggingface.co":
                raise ValueError("Unexpected audio endpoint")
            with urllib.request.urlopen(src, timeout=20) as response:
                audio = response.read(3_000_000)
            if audio[:4] != b"RIFF" or audio[8:12] != b"WAVE":
                raise ValueError("Expected WAV data")
            name = f"{int(row['id'])}.wav"
            subprocess.run([args.ffmpeg, "-loglevel", "error", "-f", "wav", "-i", "pipe:0",
                            "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", str(root / name)],
                           input=audio, check=True)
            selected[row["id"]] = name + "\t" + " ".join(row["transcription"].split())
            if len(selected) == args.count:
                break
        if len(selected) != args.count:
            raise ValueError("Not enough distinct references")
        manifest.write_text("\n".join(selected.values()), encoding="utf-8")
        print("FLEURS ja_jp validation IDs:", *selected, flush=True)
        subprocess.run([sys.executable, str(Path(__file__).with_name("Cer.py")),
                        args.exe, str(manifest), *args.models], check=True)


if __name__ == "__main__":
    main()
